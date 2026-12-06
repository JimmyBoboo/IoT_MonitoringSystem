"""FR4, T08. Parse JSON lines from the receiver and map node_id to a device name."""

import json
from pathlib import Path

import yaml

TELEMETRY_FIELDS = (
    "node_id",
    "type",
    "temperature",
    "humidity",
    "door_open",
    "sensor_ok",
    "seq",
    "rssi",
    "temp_max",
    "fw_build",
)


def load_nodes(path):
    """Read nodes.yaml and return node_id -> device_name, unit, and temp_max."""
    path = Path(path)
    with path.open(encoding="utf-8") as handle:
        document = yaml.safe_load(handle) or {}
    nodes = {}
    for entry in document.get("nodes") or []:
        node_id = _as_int(entry.get("node_id"), "node_id")
        device_name = entry.get("device_name")
        if not isinstance(device_name, str) or not device_name:
            raise ValueError(f"node {node_id} is missing device_name")
        nodes[node_id] = {
            "device_name": device_name,
            "unit": entry.get("unit") or "",
            "temp_max": entry.get("temp_max"),
        }
    if not nodes:
        raise ValueError(f"no nodes in {path}")
    return nodes


def parse_line(line, nodes):
    """Validate one JSON object and attach the CoreIOT device name.

    Telemetry fields: node_id, type, temperature, humidity, door_open,
    sensor_ok, seq, rssi, temp_max, fw_build.
    """
    text = line.strip()
    if not text:
        raise ValueError("empty line")
    try:
        payload = json.loads(text)
    except json.JSONDecodeError as exc:
        raise ValueError(f"invalid JSON: {exc.msg}") from exc
    if not isinstance(payload, dict):
        raise ValueError("line must be a JSON object")
    missing = [key for key in TELEMETRY_FIELDS if key not in payload]
    if missing:
        raise ValueError("missing fields: " + ", ".join(missing))

    node_id = _as_int(payload["node_id"], "node_id")
    info = nodes.get(node_id)
    if info is None:
        raise ValueError(f"unknown node_id {node_id}")
    kind = payload["type"]
    if not isinstance(kind, str) or not kind:
        raise ValueError("type must be a non-empty string")

    return {
        "node_id": node_id,
        "type": kind,
        "device_name": info["device_name"],
        "unit": info["unit"],
        "temperature": _as_float(payload["temperature"], "temperature"),
        "humidity": _as_float(payload["humidity"], "humidity"),
        "door_open": _as_bool(payload["door_open"], "door_open"),
        "sensor_ok": _as_bool(payload["sensor_ok"], "sensor_ok"),
        "seq": _as_int(payload["seq"], "seq"),
        "rssi": _as_int(payload["rssi"], "rssi"),
        "temp_max": _as_float(payload["temp_max"], "temp_max"),
        "fw_build": _as_int(payload["fw_build"], "fw_build"),
    }


def _as_int(value, name):
    if isinstance(value, bool) or not isinstance(value, int):
        raise ValueError(f"{name} must be an int")
    return value


def _as_float(value, name):
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise ValueError(f"{name} must be a number")
    return float(value)


def _as_bool(value, name):
    if not isinstance(value, bool):
        raise ValueError(f"{name} must be a bool")
    return value
