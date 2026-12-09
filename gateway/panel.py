"""T10, FR6. Flask page on the LAN.

Shows every unit with its latest values and the last hours as a small graph,
lets staff change temp_max and silence the local alarm. Works from local memory
and the serial line, so it keeps working when CoreIOT is unreachable (Chou's
"Do" layer close to the Thing). This is not the N06 event page.
"""

import queue
import threading
from collections import deque
from datetime import datetime

from flask import Flask, redirect, render_template_string, request

from gateway import command_router

HISTORY_POINTS = 360  # 3 hours at one reading per 30 s

_lock = threading.Lock()
_latest = {}
_history = {}
_requests = queue.Queue()  # filled by Flask, handled by the main loop
_pending_sync = {}  # device -> temp_max not yet sent to CoreIOT
_message = ""

_PAGE = """<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <title>Cold units</title>
  <style>
    :root { color-scheme: light; }
    body { font-family: sans-serif; margin: 2rem; color: #1a1a1a; background: #fff; }
    h1 { font-size: 1.4rem; font-weight: 600; }
    p { color: #444; }
    table { border-collapse: collapse; }
    th, td { border-bottom: 1px solid #ccc; text-align: left; padding: 0.45rem 0.7rem; vertical-align: middle; }
    th { font-size: 0.85rem; color: #333; }
    .alarm { color: #b00020; font-weight: 600; }
    .msg { background: #eef5ee; padding: 0.4rem 0.7rem; display: inline-block; }
    input { width: 4.5rem; }
    svg { background: #fafafa; }
  </style>
</head>
<body>
  <h1>Cold units</h1>
  <p>Latest values on this gateway. CoreIOT: {{ link }}. <a href="/events">Events</a></p>
  {% if message %}<p class="msg">{{ message }}</p>{% endif %}
  <table>
    <thead>
      <tr>
        <th>Device</th><th>Unit</th><th>Temperature</th><th>Last 3 h</th><th>Humidity</th>
        <th>Door</th><th>Sensor</th><th>temp_max</th><th>Last seen</th><th></th>
      </tr>
    </thead>
    <tbody>
      {% for row in rows %}
      <tr>
        <td>{{ row.device_name }}</td>
        <td>{{ row.unit }}</td>
        <td class="{{ 'alarm' if row.too_warm }}">{{ row.temperature_text }}</td>
        <td>{{ row.graph | safe }}</td>
        <td>{{ row.humidity_text }}</td>
        <td>{{ row.door_text }}</td>
        <td>{{ row.sensor_text }}</td>
        <td>
          <form method="post" action="/threshold">
            <input type="hidden" name="device" value="{{ row.device_name }}">
            <input name="temp_max" type="number" step="0.1" min="-30" max="15" value="{{ row.temp_max_value }}">
            <button>Set</button>
          </form>
          {% if row.pending %}<small>not synced to CoreIOT yet</small>{% endif %}
        </td>
        <td>{{ row.seen_text }}</td>
        <td>
          <form method="post" action="/silence">
            <input type="hidden" name="device" value="{{ row.device_name }}">
            <button>Silence alarm</button>
          </form>
        </td>
      </tr>
      {% else %}
      <tr><td colspan="10">No nodes loaded.</td></tr>
      {% endfor %}
    </tbody>
  </table>

  <h2 style="font-size:1.1rem">Last commands</h2>
  <table>
    {% for c in commands %}
    <tr><td>{{ c.time }}</td><td>{{ c.device_name }}</td><td>{{ c.cmd }}</td>
        <td class="{{ '' if c.ok else 'alarm' }}">{{ 'ok' if c.ok else 'failed' }} ({{ c.reason }})</td></tr>
    {% else %}
    <tr><td>No commands sent yet.</td></tr>
    {% endfor %}
  </table>

  <script>
    // reload every 5 s, but not while someone is typing a new threshold
    setInterval(() => {
      if (document.activeElement.tagName !== "INPUT") location.reload();
    }, 5000);
  </script>
</body>
</html>
"""


def seed_nodes(nodes):
    """Show every configured unit before the first reading arrives."""
    with _lock:
        for node_id, info in nodes.items():
            name = info["device_name"]
            _history.setdefault(name, deque(maxlen=HISTORY_POINTS))
            _latest.setdefault(
                name,
                {
                    "node_id": node_id,
                    "device_name": name,
                    "unit": info.get("unit") or "",
                    "temperature": None,
                    "humidity": None,
                    "door_open": None,
                    "sensor_ok": None,
                    "temp_max": info.get("temp_max"),
                    "seen_at": None,
                },
            )


def update_reading(record, seen_at):
    """Replace the latest values for one device and add to its history."""
    name = record["device_name"]
    with _lock:
        _latest[name] = {
            "node_id": record["node_id"],
            "device_name": name,
            "unit": record.get("unit") or "",
            "temperature": record["temperature"],
            "humidity": record["humidity"],
            "door_open": record["door_open"],
            "sensor_ok": record["sensor_ok"],
            "temp_max": record["temp_max"],
            "seen_at": seen_at,
        }
        if record["temperature"] is not None:
            _history.setdefault(name, deque(maxlen=HISTORY_POINTS)).append(
                (seen_at, record["temperature"])
            )


def snapshot():
    """Return a copy of the latest row for every device."""
    with _lock:
        return [dict(row) for row in _latest.values()]


def take_requests():
    """Panel actions waiting for the main loop: (kind, node_id, device_name, value)."""
    items = []
    while True:
        try:
            items.append(_requests.get_nowait())
        except queue.Empty:
            return items


def set_pending_sync(pending):
    """The main loop tells the page which thresholds still wait for CoreIOT."""
    with _lock:
        _pending_sync.clear()
        _pending_sync.update(pending)


def create_app(link_status=lambda: "unknown"):
    """Build the Flask app. Do not open a CoreIOT connection here."""
    app = Flask(__name__)

    @app.get("/")
    def index():
        global _message
        rows = []
        with _lock:
            history = {name: list(points) for name, points in _history.items()}
            pending = dict(_pending_sync)
            message, _message = _message, ""
        for row in snapshot():
            temp_max = row["temp_max"]
            rows.append(
                {
                    **row,
                    "temperature_text": _fmt_number(row["temperature"], "°C"),
                    "humidity_text": _fmt_number(row["humidity"], "%"),
                    "door_text": _fmt_door(row["door_open"]),
                    "sensor_text": _fmt_sensor(row["sensor_ok"]),
                    "seen_text": _fmt_time(row["seen_at"]),
                    "temp_max_value": "" if temp_max is None else f"{temp_max:.1f}",
                    "too_warm": row["temperature"] is not None
                    and temp_max is not None
                    and row["temperature"] > temp_max,
                    "graph": _graph(history.get(row["device_name"], []), temp_max),
                    "pending": row["device_name"] in pending,
                }
            )
        rows.sort(key=lambda row: row["device_name"])
        commands = [
            {**c, "time": datetime.fromtimestamp(c["at"]).strftime("%H:%M:%S")}
            for c in command_router.recent_results()[:8]
        ]
        return render_template_string(
            _PAGE, rows=rows, commands=commands, message=message, link=link_status()
        )

    @app.post("/threshold")
    def threshold():
        row = _find(request.form.get("device"))
        try:
            value = round(float(request.form.get("temp_max", "")), 1)
        except ValueError:
            return _back("temp_max must be a number.")
        if row is None or not -30.0 <= value <= 15.0:
            return _back("temp_max must be between -30.0 and 15.0.")
        _requests.put(("temp_max", row["node_id"], row["device_name"], value))
        return _back(f"temp_max {value} sent to {row['device_name']}.")

    @app.post("/silence")
    def silence():
        row = _find(request.form.get("device"))
        if row is None:
            return _back("Unknown device.")
        _requests.put(("silence", row["node_id"], row["device_name"], None))
        return _back(f"Silence sent to {row['device_name']}.")

    return app


def _find(device_name):
    with _lock:
        row = _latest.get(device_name)
        return dict(row) if row else None


def _back(message):
    global _message
    with _lock:
        _message = message
    return redirect("/", code=303)


def _graph(points, temp_max, width=180, height=40):
    # small inline SVG line, with the threshold as a dashed red line
    if len(points) < 2:
        return "—"
    temps = [t for _, t in points]
    low = min(temps + ([temp_max] if temp_max is not None else []))
    high = max(temps + ([temp_max] if temp_max is not None else []))
    span = (high - low) or 1.0
    start, end = points[0][0], points[-1][0]
    length = (end - start) or 1.0

    def y(t):
        return height - 2 - (t - low) / span * (height - 4)

    line = " ".join(f"{(ts - start) / length * width:.1f},{y(t):.1f}" for ts, t in points)
    svg = f'<svg width="{width}" height="{height}"><polyline fill="none" stroke="#1565c0" points="{line}"/>'
    if temp_max is not None:
        svg += f'<line x1="0" x2="{width}" y1="{y(temp_max):.1f}" y2="{y(temp_max):.1f}" stroke="#b00020" stroke-dasharray="3,3"/>'
    return svg + "</svg>"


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
