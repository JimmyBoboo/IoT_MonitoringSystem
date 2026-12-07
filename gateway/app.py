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


class _CoreiotState:
    """What the gateway has told CoreIOT so far, per device name."""

    def __init__(self, mqtt_ok):
        self.mqtt_ok = mqtt_ok
        self.connected = set()  # sub-devices that got v1/gateway/connect
        self.fw_build = {}  # last fw_build published as a client attribute


def main():
    load_dotenv(PACKAGE_DIR / ".env")
    args = _parse_args()
    nodes = serial_reader.load_nodes(args.nodes)
    buffer.open_db(args.db)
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
            if line is not None:
                _handle_line(line, nodes, state)
            command_router.tick()
            _check_liveness(nodes, state)
    except KeyboardInterrupt:
        print("stopped", flush=True)
    finally:
        if serial_port is not None:
            serial_port.close()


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
    command_router.note_fw_build(record["node_id"], record["fw_build"])

    if kind in serial_reader.READING_TYPES:
        buffer.log_reading(record, timestamp_ms)
        panel.update_reading(record, now_s)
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
    try:
        _ensure_connected(name, timestamp_ms, state)
        values = {key: record[key] for key in TELEMETRY_KEYS}
        coreiot_client.publish_telemetry(name, values, timestamp_ms=timestamp_ms)
        _publish_fw_build(name, record["fw_build"], state)
        print(f"v1/gateway/telemetry {summary}", flush=True)
    except Exception as exc:
        print(f"publish failed ({exc})", file=sys.stderr, flush=True)


def _publish_node_info(record, timestamp_ms, state):
    """Reconnect the node in CoreIOT if needed and keep fw_build current."""
    if not state.mqtt_ok:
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
    if not state.mqtt_ok:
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
        was_connected = name in state.connected
        state.connected.discard(name)
        state.fw_build.pop(name, None)
        if state.mqtt_ok and was_connected:
            try:
                # node_online goes first: after disconnect CoreIOT may drop
                # data for the device. RuleChain raises NodeOffline from it.
                coreiot_client.publish_telemetry(
                    name, {"node_online": False}, timestamp_ms=int(now_s * 1000)
                )
                coreiot_client.publish_disconnect(name)
            except Exception as exc:
                print(f"publish failed ({exc})", file=sys.stderr, flush=True)
        print(f"v1/gateway/disconnect {name} node_online=false", flush=True)


def _connect_mqtt():
    token = os.environ.get("GATEWAY_TOKEN", "")
    if not token or token == "replace-me":
        print(
            "GATEWAY_TOKEN is not set; logging locally and serving the panel",
            flush=True,
        )
        return False
    try:
        coreiot_client.connect()
    except Exception as exc:
        print(
            f"CoreIOT connect failed ({exc}); logging locally and serving the panel",
            flush=True,
        )
        return False
    return True


def _start_panel(host, port):
    app = panel.create_app()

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
