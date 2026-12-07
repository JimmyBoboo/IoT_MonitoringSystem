"""FR5, T08. Turn shared-attribute updates and RPC into serial command lines.

Wait for the ack with the same cmd_seq, retry once, then report failure.
Commands: set_config, silence_alarm, start_ota, ping.

Threads: CoreIOT messages arrive on the paho thread. They only go into a queue
here. The gateway main loop calls tick(), which writes to the serial port and
checks timeouts, so the port is only touched from one thread.

Rules from docs/message-format.md (Extensions):
- Wait at most 2 s for {"type":"ack","cmd_seq":N}, then resend the SAME cmd_seq
  once. The node acks a repeated cmd_seq again without running it twice.
- ack ok:false means the node refused the command: no retry.
- cmd_status with "error" means the receiver refused the line: no retry.
- set_config may leave out fields; ranges are temp_max -30.0..15.0 and the two
  delays 5..3600 s.
- OTA: when fw_title is cold-unit-node and fw_version is newer than the node's
  fw_build, send start_ota.
"""

import json
import queue
import threading
import time

from gateway import events

COMMANDS = ("set_config", "silence_alarm", "start_ota", "ping")
CONFIG_KEYS = ("temp_max", "temp_delay_s", "door_max_s")
OTA_KEYS = ("fw_title", "fw_version")
FW_TITLE = "cold-unit-node"

ACK_TIMEOUT_S = 2.0
MAX_SENDS = 2  # first send plus one retry

TEMP_MAX_RANGE = (-30.0, 15.0)
DELAY_RANGE = (5, 3600)

_lock = threading.Lock()
_inbox = queue.Queue()  # filled from the MQTT thread, drained by tick()
_queues = {}  # node_id -> list of commands waiting to be sent
_in_flight = {}  # node_id -> command sent and waiting for its ack
_cmd_seq = int(time.time()) & 0xFFFFFFFF
_fw_build = {}  # node_id -> fw_build last heard from the node
_ota_target = {}  # node_id -> fw_version CoreIOT offers
_ota_sent = {}  # node_id -> fw_version start_ota was sent for
_results = []  # last results, newest last, for the panel

_writer = print
_reply_rpc = None  # fn(device_name, rpc_id, data)
_nodes = {}  # node_id -> info from nodes.yaml
_names = {}  # device_name -> node_id


def setup(nodes, writer, reply_rpc=None):
    """Give the router the node list, a fn that writes one serial line, and an RPC reply fn."""
    global _writer, _reply_rpc, _nodes, _names
    _nodes = nodes
    _names = {info["device_name"]: node_id for node_id, info in nodes.items()}
    _writer = writer
    _reply_rpc = reply_rpc


def next_cmd_seq():
    """Return the next cmd_seq.

    Starts from the clock, so a restarted gateway does not reuse the cmd_seq the
    node saw last (the node would take it as a retry and not run it).
    """
    global _cmd_seq
    with _lock:
        _cmd_seq = (_cmd_seq + 1) & 0xFFFFFFFF
        if _cmd_seq == 0:
            _cmd_seq = 1
        return _cmd_seq


def build_command(node_id, cmd, temp_max=None, temp_delay_s=None, door_max_s=None, cmd_seq=None):
    """Return one JSON command line for the receiver (without newline).

    Raises ValueError for an unknown command or a value out of range.
    """
    if cmd not in COMMANDS:
        raise ValueError(f"unknown command {cmd}")
    line = {"node_id": int(node_id), "cmd": cmd}
    if cmd == "set_config":
        if temp_max is not None:
            temp_max = round(float(temp_max), 1)
            if not TEMP_MAX_RANGE[0] <= temp_max <= TEMP_MAX_RANGE[1]:
                raise ValueError(f"temp_max {temp_max} out of range")
            line["temp_max"] = temp_max
        for key, value in (("temp_delay_s", temp_delay_s), ("door_max_s", door_max_s)):
            if value is None:
                continue
            value = int(value)
            if not DELAY_RANGE[0] <= value <= DELAY_RANGE[1]:
                raise ValueError(f"{key} {value} out of range")
            line[key] = value
        if len(line) == 2:
            raise ValueError("set_config without any value")
    line["cmd_seq"] = int(cmd_seq if cmd_seq is not None else next_cmd_seq())
    return json.dumps(line, separators=(",", ":"))


# ---- input from CoreIOT (MQTT thread) ------------------------------------


def on_attributes(device_name, data):
    """Shared attributes pushed by CoreIOT or returned by an attribute request."""
    _inbox.put(("attributes", device_name, dict(data or {})))


def on_rpc(device_name, rpc_id, method, params):
    """A server-side RPC for one node, e.g. silence_alarm from the dashboard."""
    _inbox.put(("rpc", device_name, (rpc_id, method, params or {})))


# ---- input from the serial line (main thread) ----------------------------


def note_fw_build(node_id, fw_build):
    """Remember the node's firmware build; may start a waiting OTA."""
    with _lock:
        _fw_build[node_id] = fw_build
    _maybe_start_ota(node_id)


def on_ack(cmd_seq, node_id=None, ok=True):
    """Match an ack to the outstanding command. Returns True if it matched."""
    with _lock:
        for nid, command in list(_in_flight.items()):
            if command["cmd_seq"] != cmd_seq or (node_id is not None and nid != node_id):
                continue
            del _in_flight[nid]
            break
        else:
            return False
    if ok:
        _finish(command, True, "acked")
    else:
        _finish(command, False, "refused by node")
    return True


def on_cmd_status(record):
    """Radio result from the receiver.

    error -> the receiver refused the line, fail at once.
    delivered false -> retry now instead of waiting for the ack timeout.
    """
    with _lock:
        command = _match_status(record)
        if command is None:
            return
        if record.get("error"):
            del _in_flight[command["node_id"]]
        elif record.get("delivered") is False:
            command["deadline"] = 0.0  # tick() retries or fails it
            return
        else:
            return
    _finish(command, False, f"receiver error {record['error']}")


def _match_status(record):
    cmd_seq = record.get("cmd_seq")
    if cmd_seq is None:
        # Parse errors carry no cmd_seq: blame the command sent most recently.
        if not _in_flight:
            return None
        return max(_in_flight.values(), key=lambda command: command["sent_at"])
    for command in _in_flight.values():
        if command["cmd_seq"] == cmd_seq:
            return command
    return None


# ---- main loop -----------------------------------------------------------


def submit(node_id, cmd, rpc_id=None, **fields):
    """Queue one command for a node. Returns the queued command dict."""
    command = {
        "node_id": node_id,
        "cmd": cmd,
        "fields": {key: value for key, value in fields.items() if value is not None},
        "rpc_id": rpc_id,
        "cmd_seq": None,
        "line": None,
        "sends": 0,
        "sent_at": 0.0,
        "deadline": 0.0,
    }
    with _lock:
        waiting = _queues.setdefault(node_id, [])
        if cmd == "set_config":
            # Merge into a set_config that has not gone out yet; newest value wins.
            for queued in waiting:
                if queued["cmd"] == "set_config" and queued["rpc_id"] is None and rpc_id is None:
                    queued["fields"].update(command["fields"])
                    return queued
        waiting.append(command)
    return command


def tick(now=None):
    """Handle CoreIOT input, send queued commands, retry or fail on timeout."""
    now = time.monotonic() if now is None else now
    _drain_inbox()
    failed = []
    with _lock:
        for node_id, command in list(_in_flight.items()):
            if now < command["deadline"]:
                continue
            if command["sends"] < MAX_SENDS:
                _send(command, now)
            else:
                del _in_flight[node_id]
                failed.append(command)
        to_send = []
        for node_id, waiting in _queues.items():
            if waiting and node_id not in _in_flight:
                to_send.append(waiting.pop(0))
    for command in failed:
        _finish(command, False, "no ack")
    for command in to_send:
        try:
            command["line"] = build_command(
                command["node_id"], command["cmd"], **command["fields"]
            )
        except ValueError as exc:
            _finish(command, False, str(exc))
            continue
        command["cmd_seq"] = json.loads(command["line"])["cmd_seq"]
        with _lock:
            _in_flight[command["node_id"]] = command
            _send(command, now)


def recent_results():
    """Return the last command results, newest first."""
    with _lock:
        return list(reversed(_results))


def pending():
    """Return the commands in flight and waiting, for logging and the panel."""
    with _lock:
        return {
            "in_flight": [dict(command) for command in _in_flight.values()],
            "waiting": [dict(command) for waiting in _queues.values() for command in waiting],
        }


# ---- internals -----------------------------------------------------------


def _send(command, now):
    command["sends"] += 1
    command["sent_at"] = now
    command["deadline"] = now + ACK_TIMEOUT_S
    try:
        _writer(command["line"])
    except Exception as exc:  # serial unplugged: let the timeout fail it
        print(f"command write failed ({exc})", flush=True)
    retry = " (retry)" if command["sends"] > 1 else ""
    print(f"command -> receiver{retry} {command['line']}", flush=True)


def _drain_inbox():
    while True:
        try:
            kind, device_name, data = _inbox.get_nowait()
        except queue.Empty:
            return
        node_id = _names.get(device_name)
        if node_id is None:
            print(f"command for unknown device {device_name} ignored", flush=True)
            if kind == "rpc":
                _reply(device_name, data[0], {"success": False, "error": "unknown device"})
            continue
        if kind == "attributes":
            _handle_attributes(node_id, data)
        else:
            _handle_rpc(node_id, device_name, *data)


def _handle_attributes(node_id, data):
    fields = {key: data[key] for key in CONFIG_KEYS if data.get(key) is not None}
    events.set_delays(node_id, fields.get("temp_delay_s"), fields.get("door_max_s"))
    if fields:
        submit(node_id, "set_config", **fields)
    if data.get("fw_title") is not None or data.get("fw_version") is not None:
        if data.get("fw_title", FW_TITLE) == FW_TITLE and data.get("fw_version") is not None:
            with _lock:
                _ota_target[node_id] = str(data["fw_version"])
            _maybe_start_ota(node_id)


def _handle_rpc(node_id, device_name, rpc_id, method, params):
    if method not in COMMANDS:
        _reply(device_name, rpc_id, {"success": False, "error": f"unknown method {method}"})
        return
    fields = {}
    if method == "set_config" and isinstance(params, dict):
        fields = {key: params.get(key) for key in CONFIG_KEYS}
    submit(node_id, method, rpc_id=rpc_id, **fields)


def _maybe_start_ota(node_id):
    with _lock:
        target = _ota_target.get(node_id)
        current = _fw_build.get(node_id)
        if target is None or current is None or _ota_sent.get(node_id) == target:
            return
        try:
            newer = int(target) > int(current)
        except ValueError:
            return
        if not newer:
            return
        _ota_sent[node_id] = target
    print(f"OTA: node {node_id} has build {current}, CoreIOT offers {target}", flush=True)
    submit(node_id, "start_ota")


def _finish(command, ok, reason):
    name = _nodes.get(command["node_id"], {}).get("device_name", command["node_id"])
    result = {
        "node_id": command["node_id"],
        "device_name": name,
        "cmd": command["cmd"],
        "cmd_seq": command["cmd_seq"],
        "ok": ok,
        "reason": reason,
        "at": time.time(),
    }
    with _lock:
        _results.append(result)
        del _results[:-20]
        if command["cmd"] == "start_ota" and not ok:
            _ota_sent.pop(command["node_id"], None)  # try again on the next notice
    status = "ok" if ok else "FAILED"
    print(f"command {status} {name} {command['cmd']} cmd_seq={command['cmd_seq']} ({reason})", flush=True)
    if command["rpc_id"] is not None:
        data = {"success": ok}
        if not ok:
            data["error"] = reason
        _reply(name, command["rpc_id"], data)


def _reply(device_name, rpc_id, data):
    if _reply_rpc is None or rpc_id is None:
        return
    try:
        _reply_rpc(device_name, rpc_id, data)
    except Exception as exc:
        print(f"RPC reply failed ({exc})", flush=True)
