"""Gateway entry point.

Reads JSON lines from stdin or a receiver serial port, stores them, publishes
them through the CoreIOT gateway API, and serves the local panel.
"""

import argparse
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


def main():
    load_dotenv(PACKAGE_DIR / ".env")
    args = _parse_args()
    nodes = serial_reader.load_nodes(args.nodes)
    buffer.open_db(args.db)
    panel.seed_nodes(nodes)
    _start_panel(args.panel_host, args.panel_port)
    mqtt_ok = _connect_mqtt()
    seen = set()
    names = ", ".join(module.__name__.split(".")[-1] for module in MODULES)
    print(f"gateway up ({names})", flush=True)
    print(f"panel http://{args.panel_host}:{args.panel_port}", flush=True)
    try:
        for line in _lines(args):
            if line is None:
                _check_liveness(nodes, seen, mqtt_ok)
                continue
            try:
                record = serial_reader.parse_line(line, nodes)
            except ValueError as exc:
                print(f"skip: {exc}", file=sys.stderr, flush=True)
                continue
            now_s = time.time()
            liveness.note_reading(record["node_id"], now_s)
            buffer.log_reading(record, int(now_s * 1000))
            panel.update_reading(record, now_s)
            _publish(record, int(now_s * 1000), seen, mqtt_ok)
            _check_liveness(nodes, seen, mqtt_ok)
    except KeyboardInterrupt:
        print("stopped", flush=True)


def _publish(record, timestamp_ms, seen, mqtt_ok):
    name = record["device_name"]
    if record["type"] != "telemetry":
        print(f"stored {name} type={record['type']}", flush=True)
        return
    if not mqtt_ok:
        print(
            f"local {name} seq={record['seq']} temperature={record['temperature']}",
            flush=True,
        )
        return
    try:
        if name not in seen:
            coreiot_client.publish_connect(name)
            seen.add(name)
            print(f"v1/gateway/connect {name}", flush=True)
        values = {key: record[key] for key in TELEMETRY_KEYS}
        coreiot_client.publish_telemetry(name, values, timestamp_ms=timestamp_ms)
        if record.get("fw_build") is not None:
            coreiot_client.publish_client_attributes(name, {"fw_build": record["fw_build"]})
        print(
            f"v1/gateway/telemetry {name} seq={record['seq']} temperature={record['temperature']}",
            flush=True,
        )
    except Exception as exc:
        print(f"publish failed ({exc})", file=sys.stderr, flush=True)


def _check_liveness(nodes, seen, mqtt_ok):
    now_s = time.time()
    for node_id in liveness.nodes_to_disconnect(now_s):
        info = nodes.get(node_id)
        if info is None:
            continue
        name = info["device_name"]
        seen.discard(name)
        if mqtt_ok:
            try:
                coreiot_client.publish_disconnect(name)
            except Exception as exc:
                print(f"publish failed ({exc})", file=sys.stderr, flush=True)
        print(f"v1/gateway/disconnect {name}", flush=True)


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


def _lines(args):
    if args.port:
        yield from _serial_lines(args.port, args.baud)
    else:
        yield from _stdin_lines()


def _stdin_lines():
    # Read the pipe ourselves. readline() can pull later lines into its own
    # buffer, and select() would then wait even though those lines are already here.
    fd = sys.stdin.fileno()
    pending = ""
    while True:
        ready, _, _ = select.select([fd], [], [], 1.0)
        if not ready:
            yield None
            continue
        chunk = os.read(fd, 4096)
        if chunk == b"":
            if pending:
                yield pending
                pending = ""
            while True:
                time.sleep(1.0)
                yield None
        pending += chunk.decode("utf-8", errors="replace")
        while "\n" in pending:
            line, pending = pending.split("\n", 1)
            yield line


def _serial_lines(port, baud):
    import serial

    ser = serial.Serial(port, baud, timeout=1)
    pending = ""
    try:
        while True:
            chunk = ser.read(256)
            if not chunk:
                yield None
                continue
            pending += chunk.decode("utf-8", errors="replace")
            while "\n" in pending:
                line, pending = pending.split("\n", 1)
                yield line
    finally:
        ser.close()


if __name__ == "__main__":
    main()
