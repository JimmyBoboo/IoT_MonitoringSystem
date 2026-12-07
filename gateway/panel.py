"""T10, FR6. Flask page on the LAN.

Shows every unit and its latest values. History, threshold controls, and the
alarm-silence button come later. Works from local memory, including when
CoreIOT is unreachable. This is not the N06 event page.
"""

import threading
from datetime import datetime

from flask import Flask, render_template_string

_lock = threading.Lock()
_latest = {}

_PAGE = """<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta http-equiv="refresh" content="5">
  <title>Cold units</title>
  <style>
    :root { color-scheme: light; }
    body { font-family: sans-serif; margin: 2rem; color: #1a1a1a; background: #fff; }
    h1 { font-size: 1.4rem; font-weight: 600; }
    p { color: #444; }
    table { border-collapse: collapse; }
    th, td { border-bottom: 1px solid #ccc; text-align: left; padding: 0.45rem 0.7rem; }
    th { font-size: 0.85rem; color: #333; }
  </style>
</head>
<body>
  <h1>Cold units</h1>
  <p>Latest values on this gateway. The page refreshes every 5 seconds. <a href="/events">Events</a></p>
  <table>
    <thead>
      <tr>
        <th>Device</th>
        <th>Unit</th>
        <th>Temperature</th>
        <th>Humidity</th>
        <th>Door</th>
        <th>Sensor</th>
        <th>Last seen</th>
      </tr>
    </thead>
    <tbody>
      {% for row in rows %}
      <tr>
        <td>{{ row.device_name }}</td>
        <td>{{ row.unit }}</td>
        <td>{{ row.temperature_text }}</td>
        <td>{{ row.humidity_text }}</td>
        <td>{{ row.door_text }}</td>
        <td>{{ row.sensor_text }}</td>
        <td>{{ row.seen_text }}</td>
      </tr>
      {% else %}
      <tr><td colspan="7">No nodes loaded.</td></tr>
      {% endfor %}
    </tbody>
  </table>
</body>
</html>
"""


def seed_nodes(nodes):
    """Show every configured unit before the first reading arrives."""
    with _lock:
        for info in nodes.values():
            name = info["device_name"]
            _latest.setdefault(
                name,
                {
                    "device_name": name,
                    "unit": info.get("unit") or "",
                    "temperature": None,
                    "humidity": None,
                    "door_open": None,
                    "sensor_ok": None,
                    "seen_at": None,
                },
            )


def update_reading(record, seen_at):
    """Replace the latest values for one device."""
    with _lock:
        _latest[record["device_name"]] = {
            "device_name": record["device_name"],
            "unit": record.get("unit") or "",
            "temperature": record["temperature"],
            "humidity": record["humidity"],
            "door_open": record["door_open"],
            "sensor_ok": record["sensor_ok"],
            "seen_at": seen_at,
        }


def snapshot():
    """Return a copy of the latest row for every device."""
    with _lock:
        return [dict(row) for row in _latest.values()]


def create_app():
    """Build the Flask app. Do not open a CoreIOT connection here."""
    app = Flask(__name__)

    @app.get("/")
    def index():
        rows = []
        for row in snapshot():
            rows.append(
                {
                    **row,
                    "temperature_text": _fmt_number(row["temperature"], "°C"),
                    "humidity_text": _fmt_number(row["humidity"], "%"),
                    "door_text": _fmt_door(row["door_open"]),
                    "sensor_text": _fmt_sensor(row["sensor_ok"]),
                    "seen_text": _fmt_time(row["seen_at"]),
                }
            )
        rows.sort(key=lambda row: row["device_name"])
        return render_template_string(_PAGE, rows=rows)

    return app


def _fmt_number(value, unit):
    if value is None:
        return "—"
    return f"{value:.1f} {unit}"


def _fmt_door(value):
    if value is None:
        return "—"
    return "open" if value else "closed"


def _fmt_sensor(value):
    if value is None:
        return "—"
    return "ok" if value else "fault"


def _fmt_time(seen_at):
    if seen_at is None:
        return "—"
    return datetime.fromtimestamp(seen_at).strftime("%Y-%m-%d %H:%M:%S")
