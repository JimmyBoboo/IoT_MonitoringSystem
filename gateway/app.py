"""Gateway entry point.

Reads JSON lines from stdin or a receiver serial port, stores them, publishes
them through the CoreIOT gateway API, and serves the local panel.
"""

import argparse
import json
import os
import select
import sys
import threading
import time
from pathlib import Path

from dotenv import load_dotenv

from gateway import (
    anomaly,
    buffer,
    command_router,
    coreiot_client,
    events,
    liveness,
    panel,
    serial_reader,
)

MODULES = (
    serial_reader,
    coreiot_client,
    command_router,
    buffer,
    liveness,
    panel,
    events,
    anomaly,
)

PACKAGE_DIR = Path(__file__).resolve().parent
DEFAULT_NODES = PACKAGE_DIR / "nodes.yaml"
DEFAULT_DB = PACKAGE_DIR / "data" / "readings.db"

TELEMETRY_KEYS = ("temperature", "humidity", "door_open", "sensor_ok", "rssi", "seq")

# Buffered points sent per main-loop pass, so serial lines keep flowing during a replay.
BACKFILL_BATCH = 100


class _CoreiotState:
    """What the gateway has told CoreIOT so far, per device name."""

    def __init__(self, mqtt_ok):
        self.mqtt_ok = mqtt_ok  # a token is set and CoreIOT did not reject it
        self.link_up = False  # MQTT link up at the last check
        self.connected = set()  # sub-devices that got v1/gateway/connect
        self.fw_build = {}  # last fw_build published as a client attribute
        self.offline_unsent = set()  # went silent while the link was down
        self.last_ai = time.time()  # first AI window 10 min after start
        self.pending_req = {}  # panel thresholds not sent to CoreIOT yet (device -> temp_max)


def main():
    load_dotenv(PACKAGE_DIR / ".env")
    args = _parse_args()
    nodes = serial_reader.load_nodes(args.nodes)
    buffer.open_db(args.db)
    events.open_db(args.db, nodes)
    for info in nodes.values():
        if not anomaly.load(info["device_name"]):
            print(f"no AI model for {info['device_name']} yet (python -m gateway.train_anomaly)", flush=True)
    panel.seed_nodes(nodes)
    _start_panel(args.panel_host, args.panel_port)
    state = _CoreiotState(_connect_mqtt())
    serial_port = _open_serial(args.port, args.baud) if args.port else None
    _setup_commands(nodes, serial_port, state)
    names = ", ".join(module.__name__.split(".")[-1] for module in MODULES)
    print(f"gateway up ({names})", flush=True)
    print(f"panel http://{args.panel_host}:{args.panel_port}", flush=True)
    try:
        lines = _serial_lines(serial_port) if serial_port else _stdin_lines()
        for line in lines:
            _handle_panel(state)
            if line is not None:
                _handle_line(line, nodes, state)
            command_router.tick()
            _check_liveness(nodes, state)
            _check_link(state)
            _check_anomaly(nodes, state)
    except KeyboardInterrupt:
        print("stopped", flush=True)
    finally:
        if serial_port is not None:
            serial_port.close()


def _handle_panel(state):
    """T10: run the buttons from the local panel."""
    for kind, node_id, name, value in panel.take_requests():
        if kind == "silence":
            command_router.submit(node_id, "silence_alarm")
        else:
            # set it on the node at once so the panel works without internet (TC6),
            # and send it to CoreIOT, which stays the source of truth (FR14)
            command_router.submit(node_id, "set_config", temp_max=value)
            state.pending_req[name] = value
    if state.pending_req and state.mqtt_ok and coreiot_client.is_connected():
        for name, value in list(state.pending_req.items()):
            try:
                coreiot_client.publish_client_attributes(name, {"temp_max_req": value})
            except Exception as exc:
                print(f"publish failed ({exc})", file=sys.stderr, flush=True)
                break
            del state.pending_req[name]
            print(f"v1/gateway/attributes {name} temp_max_req={value} (panel)", flush=True)
    panel.set_pending_sync(state.pending_req)


def _setup_commands(nodes, serial_port, state):
    """Wire CoreIOT attribute updates and RPC to the command router."""
    if serial_port is not None:

        def write(line):
            serial_port.write((line + "\n").encode("utf-8"))
            serial_port.flush()

    else:

        def write(line):
            pass  # --stdin: the router already prints the line it would send

    reply = coreiot_client.reply_rpc if state.mqtt_ok else None
    command_router.setup(nodes, write, reply_rpc=reply)
    if state.mqtt_ok:
        coreiot_client.set_handlers(
            on_attributes=command_router.on_attributes,
            on_rpc=command_router.on_rpc,
        )


def _handle_line(line, nodes, state):
    try:
        record = serial_reader.parse_line(line, nodes)
    except ValueError as exc:
        print(f"skip: {exc}", file=sys.stderr, flush=True)
        return
    if record is None:
        # Unknown type or no node_id: ignore, as docs/message-format.md asks.
        return
    kind = record["type"]
    if kind == "receiver":
        print(f"receiver {json.dumps(record['payload'], separators=(',', ':'))}", flush=True)
        return
    if kind == "cmd_status":
        print(
            f"cmd_status {record['device_name']} cmd_seq={record['cmd_seq']} "
            f"delivered={record['delivered']} error={record['error']}",
            flush=True,
        )
        command_router.on_cmd_status(record)
        return

    now_s = time.time()
    timestamp_ms = int(now_s * 1000)
    # Any line from the node (reading, ack, config report) shows it is alive.
    liveness.note_reading(record["node_id"], now_s)
    state.offline_unsent.discard(record["device_name"])
    command_router.note_fw_build(record["node_id"], record["fw_build"])

    if kind in serial_reader.READING_TYPES:
        buffer.log_reading(record, timestamp_ms)
        panel.update_reading(record, now_s)
        events.check_reading(record, now_s)
        _publish_reading(record, timestamp_ms, state)
    elif kind == "ack":
        print(
            f"ack {record['device_name']} cmd_seq={record['cmd_seq']} ok={record['ok']} "
            f"temp_max={record['temp_max']}",
            flush=True,
        )
        if not command_router.on_ack(record["cmd_seq"], record["node_id"], record["ok"]):
            print(f"ack cmd_seq={record['cmd_seq']} matches no waiting command", flush=True)
        _publish_node_info(record, timestamp_ms, state)
    elif kind == "config_report":
        _publish_config_report(record, timestamp_ms, state)


def _publish_reading(record, timestamp_ms, state):
    name = record["device_name"]
    summary = f"{name} {record['type']} seq={record['seq']} temperature={record['temperature']}"
    if not state.mqtt_ok:
        print(f"local {summary}", flush=True)
        return
    values = {key: record[key] for key in TELEMETRY_KEYS}
    if not coreiot_client.is_connected():
        buffer.enqueue_reading(name, values, timestamp_ms)
        print(f"buffered {summary} (CoreIOT offline)", flush=True)
        return
    try:
        _ensure_connected(name, timestamp_ms, state)
        coreiot_client.publish_telemetry(name, values, timestamp_ms=timestamp_ms)
    except Exception as exc:
        buffer.enqueue_reading(name, values, timestamp_ms)
        print(f"buffered {summary} (publish failed: {exc})", file=sys.stderr, flush=True)
        return
    try:
        _publish_fw_build(name, record["fw_build"], state)
    except Exception as exc:
        print(f"publish failed ({exc})", file=sys.stderr, flush=True)
    print(f"v1/gateway/telemetry {summary}", flush=True)


def _publish_node_info(record, timestamp_ms, state):
    """Reconnect the node in CoreIOT if needed and keep fw_build current."""
    if not state.mqtt_ok or not coreiot_client.is_connected():
        return
    name = record["device_name"]
    try:
        _ensure_connected(name, timestamp_ms, state)
        _publish_fw_build(name, record["fw_build"], state)
    except Exception as exc:
        print(f"publish failed ({exc})", file=sys.stderr, flush=True)


def _publish_config_report(record, timestamp_ms, state):
    """Forward a local threshold change as client attribute temp_max_req.

    Only when local_request is true. RuleChain saves it as shared temp_max and
    CoreIOT pushes it back; the command router then sends set_config. The node
    repeats the report until that set_config arrives, so each repeat is sent on.
    """
    name = record["device_name"]
    if not record["local_request"]:
        print(f"config_report {name} temp_max={record['temp_max']} (not local, ignored)", flush=True)
        return
    if not state.mqtt_ok or not coreiot_client.is_connected():
        # Not buffered: the node repeats the report until set_config arrives.
        print(f"local {name} temp_max_req={record['temp_max']} (CoreIOT offline)", flush=True)
        return
    try:
        _ensure_connected(name, timestamp_ms, state)
        coreiot_client.publish_client_attributes(name, {"temp_max_req": record["temp_max"]})
        _publish_fw_build(name, record["fw_build"], state)
        print(f"v1/gateway/attributes {name} temp_max_req={record['temp_max']}", flush=True)
    except Exception as exc:
        print(f"publish failed ({exc})", file=sys.stderr, flush=True)


def _ensure_connected(name, timestamp_ms, state):
    """Send v1/gateway/connect and node_online true the first time a node is heard.

    Also after a disconnect: CoreIOT stops routing attributes and RPC for the
    device until it gets connect again.
    """
    if name in state.connected:
        return
    coreiot_client.publish_connect(name)
    coreiot_client.publish_telemetry(name, {"node_online": True}, timestamp_ms=timestamp_ms)
    state.connected.add(name)
    print(f"v1/gateway/connect {name} node_online=true", flush=True)
    # Fetch the thresholds and the OTA notice: they may have changed while the
    # node (or the gateway) was offline. The answer goes to the command router.
    coreiot_client.request_shared_attributes(
        name, command_router.CONFIG_KEYS + command_router.OTA_KEYS
    )


def _publish_fw_build(name, fw_build, state):
    """Publish fw_build as a client attribute when it is new or has changed."""
    if fw_build is None or state.fw_build.get(name) == fw_build:
        return
    coreiot_client.publish_client_attributes(name, {"fw_build": fw_build})
    state.fw_build[name] = fw_build


def _check_liveness(nodes, state):
    now_s = time.time()
    for node_id in liveness.nodes_to_disconnect(now_s):
        info = nodes.get(node_id)
        if info is None:
            continue
        name = info["device_name"]
        events.node_offline(node_id, now_s)
        state.connected.discard(name)
        state.fw_build.pop(name, None)
        print(f"{name} silent for {liveness.OFFLINE_AFTER_S} s", flush=True)
        if not state.mqtt_ok:
            continue
        if not _publish_offline(name, now_s):
            # Link down: tell CoreIOT when it is back, if the node is still silent.
            state.offline_unsent.add(name)


def _publish_offline(name, now_s):
    """Publish node_online false and v1/gateway/disconnect. False if CoreIOT is offline."""
    if not coreiot_client.is_connected():
        return False
    try:
        # node_online goes first: after disconnect CoreIOT may drop
        # data for the device. RuleChain raises NodeOffline from it.
        coreiot_client.publish_telemetry(
            name, {"node_online": False}, timestamp_ms=int(now_s * 1000)
        )
        coreiot_client.publish_disconnect(name)
    except Exception as exc:
        print(f"publish failed ({exc})", file=sys.stderr, flush=True)
        return False
    print(f"v1/gateway/disconnect {name} node_online=false", flush=True)
    return True


def _check_link(state):
    """Notice the MQTT link going down or coming back, and replay the buffer."""
    if not state.mqtt_ok:
        return
    up = coreiot_client.is_connected()
    if state.link_up and not up:
        # CoreIOT forgets the sub-devices; send connect again once it is back.
        state.connected.clear()
        state.fw_build.clear()
        print("CoreIOT offline: buffering readings in SQLite", flush=True)
    elif up and not state.link_up:
        waiting = buffer.pending_count()
        print(f"CoreIOT online: {waiting} buffered readings to upload", flush=True)
    state.link_up = up
    if not up:
        return
    for name in sorted(state.offline_unsent):
        if _publish_offline(name, time.time()):
            state.offline_unsent.discard(name)
    _upload_backlog()


def _upload_backlog():
    """Send one batch from the buffer with backfill:true. Oldest first."""
    rows = buffer.pending_readings(BACKFILL_BATCH)
    if not rows:
        return
    by_device = {}
    for row in rows:
        by_device.setdefault(row["device_name"], []).append(row)
    for name, device_rows in by_device.items():
        points = [(row["ts_ms"], row["values"]) for row in device_rows]
        try:
            coreiot_client.publish_telemetry_batch(name, points, backfill=True)
        except Exception as exc:
            print(f"backfill failed ({exc}); trying again later", file=sys.stderr, flush=True)
            return
        buffer.mark_uploaded(row["id"] for row in device_rows)
        print(f"backfill {name} {len(points)} readings", flush=True)
    left = buffer.pending_count()
    if left == 0:
        print("backfill done", flush=True)


def _check_anomaly(nodes, state):
    """T09: score the last 10 minutes of each unit, once per window."""
    now_s = time.time()
    if now_s - state.last_ai < anomaly.WINDOW_S:
        return
    state.last_ai = now_s
    for node_id, info in nodes.items():
        name = info["device_name"]
        rows = buffer.readings_for(node_id, (now_s - anomaly.WINDOW_S) * 1000)
        result = anomaly.score_window(name, rows)
        if result is None:
            continue
        score, ai_event = result
        print(f"ai {name} anomaly_score={score} ai_event={ai_event}", flush=True)
        events.check_ai(node_id, ai_event, score, now_s)
        if not state.mqtt_ok:
            continue
        # RuleChain treats "none" as a normal window
        values = {"anomaly_score": score, "ai_event": ai_event or "none"}
        try:
            coreiot_client.publish_telemetry(name, values, timestamp_ms=int(now_s * 1000))
        except Exception:
            buffer.enqueue_reading(name, values, int(now_s * 1000))


def _connect_mqtt():
    token = os.environ.get("GATEWAY_TOKEN", "")
    if not token or token == "replace-me":
        print(
            "GATEWAY_TOKEN is not set; logging locally and serving the panel",
            flush=True,
        )
        return False
    try:
        # keep_trying: with no network at start-up, paho keeps retrying and
        # readings go to the SQLite buffer until the link is up.
        coreiot_client.connect(keep_trying=True)
    except Exception as exc:
        print(
            f"CoreIOT connect failed ({exc}); logging locally and serving the panel",
            flush=True,
        )
        return False
    return True


def _start_panel(host, port):
    app = panel.create_app(lambda: "online" if coreiot_client.is_connected() else "offline")
    events.register(app)

    def serve():
        try:
            app.run(host=host, port=port, use_reloader=False, threaded=True)
        except Exception as exc:
            print(f"panel failed ({exc})", file=sys.stderr, flush=True)

    threading.Thread(target=serve, name="panel", daemon=True).start()


def _parse_args():
    env_baud = os.environ.get("SERIAL_BAUD", "115200")
    parser = argparse.ArgumentParser(description="Cold-storage gateway")
    parser.add_argument("--stdin", action="store_true", help="Read JSON lines from stdin")
    parser.add_argument("--port", help="Serial port, for example /dev/ttyUSB0")
    parser.add_argument("--baud", type=int, default=int(env_baud))
    parser.add_argument("--nodes", default=str(DEFAULT_NODES))
    parser.add_argument("--db", default=str(DEFAULT_DB))
    parser.add_argument("--panel-host", default="127.0.0.1")
    # 5000 is AirPlay on macOS, so the panel would not reliably get the port.
    parser.add_argument("--panel-port", type=int, default=8080)
    args = parser.parse_args()
    if args.stdin and args.port:
        parser.error("use either --stdin or --port")
    return args


def _stdin_lines():
    # Read the pipe ourselves. readline() can pull later lines into its own
    # buffer, and select() would then wait even though those lines are already here.
    fd = sys.stdin.fileno()
    pending = ""
    while True:
        ready, _, _ = select.select([fd], [], [], 0.5)
        if not ready:
            yield None
            continue
        chunk = os.read(fd, 4096)
        if chunk == b"":
            if pending:
                yield pending
                pending = ""
            while True:
                time.sleep(0.5)
                yield None
        pending += chunk.decode("utf-8", errors="replace")
        while "\n" in pending:
            line, pending = pending.split("\n", 1)
            yield line


def _open_serial(port, baud):
    import serial

    # Short timeout so the command router can check ack deadlines often.
    return serial.Serial(port, baud, timeout=0.5)


def _serial_lines(ser):
    pending = ""
    while True:
        chunk = ser.read(256)
        if not chunk:
            yield None
            continue
        pending += chunk.decode("utf-8", errors="replace")
        while "\n" in pending:
            line, pending = pending.split("\n", 1)
            yield line


if __name__ == "__main__":
    main()
