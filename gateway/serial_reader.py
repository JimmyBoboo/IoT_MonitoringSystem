"""FR4, T08. Parse JSON lines from the receiver and map node_id to a device name."""

import json
from pathlib import Path

import yaml

# Lines with a reading. door_event has the same keys as telemetry and is sent
# at once on every debounced door change (docs/message-format.md, Extensions).
READING_TYPES = ("telemetry", "door_event")

READING_FIELDS = (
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

ACK_FIELDS = ("node_id", "type", "cmd_seq", "ok", "temp_max", "fw_build", "rssi")

CONFIG_REPORT_FIELDS = (
    "node_id",
    "type",
    "temp_max",
    "local_request",
    "seq",
    "fw_build",
    "rssi",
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
    """Validate one JSON line from the receiver.

    Returns a dict with a "type" key, or None for a line the gateway does not
    handle (unknown type, or no node_id). Raises ValueError for a broken line.

    Types:
      telemetry, door_event  reading; temperature and humidity may be None
                             (sensor failure, sensor_ok false)
      ack                    the node handled command cmd_seq
      config_report          temp_max changed locally on the node
      cmd_status             radio result of a command line (node_id may be None)
      receiver               receiver diagnostics, log only
    """
    payload = _load_object(line)
    kind = payload.get("type")
    if not isinstance(kind, str) or not kind:
        raise ValueError("type must be a non-empty string")

    if kind == "receiver":
        return {"type": "receiver", "payload": payload}
    if kind == "cmd_status":
        return _parse_cmd_status(payload, nodes)
    if "node_id" not in payload:
        return None
    if kind in READING_TYPES:
        return _parse_reading(payload, kind, nodes)
    if kind == "ack":
        return _parse_ack(payload, nodes)
    if kind == "config_report":
        return _parse_config_report(payload, nodes)
    return None


def _load_object(line):
    text = line.strip()
    if not text:
        raise ValueError("empty line")
    try:
        payload = json.loads(text)
    except json.JSONDecodeError as exc:
        raise ValueError(f"invalid JSON: {exc.msg}") from exc
    if not isinstance(payload, dict):
        raise ValueError("line must be a JSON object")
    return payload


def _node(payload, fields, nodes):
    missing = [key for key in fields if key not in payload]
    if missing:
        raise ValueError(f"{payload.get('type')}: missing fields: " + ", ".join(missing))
    node_id = _as_int(payload["node_id"], "node_id")
    info = nodes.get(node_id)
    if info is None:
        raise ValueError(f"unknown node_id {node_id}")
    return node_id, info


def _parse_reading(payload, kind, nodes):
    node_id, info = _node(payload, READING_FIELDS, nodes)
    return {
        "node_id": node_id,
        "type": kind,
        "device_name": info["device_name"],
        "unit": info["unit"],
        "temperature": _as_float_or_none(payload["temperature"], "temperature"),
        "humidity": _as_float_or_none(payload["humidity"], "humidity"),
        "door_open": _as_bool(payload["door_open"], "door_open"),
        "sensor_ok": _as_bool(payload["sensor_ok"], "sensor_ok"),
        "seq": _as_int(payload["seq"], "seq"),
        "rssi": _as_int(payload["rssi"], "rssi"),
        "temp_max": _as_float(payload["temp_max"], "temp_max"),
        "fw_build": _as_int(payload["fw_build"], "fw_build"),
    }


def _parse_ack(payload, nodes):
    node_id, info = _node(payload, ACK_FIELDS, nodes)
    return {
        "node_id": node_id,
        "type": "ack",
        "device_name": info["device_name"],
        "cmd_seq": _as_int(payload["cmd_seq"], "cmd_seq"),
        "ok": _as_bool(payload["ok"], "ok"),
        "temp_max": _as_float(payload["temp_max"], "temp_max"),
        "fw_build": _as_int(payload["fw_build"], "fw_build"),
        "rssi": _as_int(payload["rssi"], "rssi"),
    }


def _parse_config_report(payload, nodes):
    node_id, info = _node(payload, CONFIG_REPORT_FIELDS, nodes)
    return {
        "node_id": node_id,
        "type": "config_report",
        "device_name": info["device_name"],
        "temp_max": _as_float(payload["temp_max"], "temp_max"),
        "local_request": _as_bool(payload["local_request"], "local_request"),
        "seq": _as_int(payload["seq"], "seq"),
        "fw_build": _as_int(payload["fw_build"], "fw_build"),
        "rssi": _as_int(payload["rssi"], "rssi"),
    }


def _parse_cmd_status(payload, nodes):
    # A line the receiver could not parse is answered without node_id or cmd_seq,
    # only {"delivered": false, "error": "..."}. Keep it, so the command router
    # can fail the command that is waiting.
    node_id = payload.get("node_id")
    device_name = None
    if node_id is not None:
        node_id = _as_int(node_id, "node_id")
        info = nodes.get(node_id)
        device_name = info["device_name"] if info else None
    cmd_seq = payload.get("cmd_seq")
    if cmd_seq is not None:
        cmd_seq = _as_int(cmd_seq, "cmd_seq")
    attempts = payload.get("attempts")
    if attempts is not None:
        attempts = _as_int(attempts, "attempts")
    error = payload.get("error")
    return {
        "type": "cmd_status",
        "node_id": node_id,
        "device_name": device_name,
        "cmd_seq": cmd_seq,
        "delivered": _as_bool(payload.get("delivered", False), "delivered"),
        "attempts": attempts,
        "error": str(error) if error is not None else None,
    }


def _as_int(value, name):
    if isinstance(value, bool) or not isinstance(value, int):
        raise ValueError(f"{name} must be an int")
    return value


def _as_float(value, name):
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise ValueError(f"{name} must be a number")
    return float(value)


def _as_float_or_none(value, name):
    if value is None:
        return None
    return _as_float(value, name)


def _as_bool(value, name):
    if not isinstance(value, bool):
        raise ValueError(f"{name} must be a bool")
    return value
