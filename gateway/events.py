"""N06 bonus. Event page, separate from the T10 panel.

Own logic: open an event when an alarm or ai_event starts, track the peak value,
and close it when the alarm clears. Each event stores unit, type, start, end, and peak.
The list exports to CSV.
"""

import csv
import io
import sqlite3
import threading
from datetime import datetime

from flask import Response, render_template_string

# Demo delays, same as the node and RuleChain. CoreIOT overrides them (set_delays).
DEFAULT_TEMP_DELAY_S = 15
DEFAULT_DOOR_MAX_S = 20

_lock = threading.Lock()  # the Flask thread reads while the main loop writes
_conn = None
_nodes = {}

_PAGE = """<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta http-equiv="refresh" content="5">
  <title>Events</title>
  <style>
    body { font-family: sans-serif; margin: 2rem; color: #1a1a1a; background: #fff; }
    h1 { font-size: 1.4rem; font-weight: 600; }
    table { border-collapse: collapse; }
    th, td { border-bottom: 1px solid #ccc; text-align: left; padding: 0.45rem 0.7rem; }
    th { font-size: 0.85rem; color: #333; }
    .open { color: #b00020; font-weight: 600; }
  </style>
</head>
<body>
  <h1>Events</h1>
  <p>Alarms seen by the gateway. <a href="/events.csv">Download CSV</a> · <a href="/">Panel</a></p>
  <table>
    <thead>
      <tr><th>Unit</th><th>Device</th><th>Type</th><th>Start</th><th>End</th><th>Duration</th><th>Peak</th></tr>
    </thead>
    <tbody>
      {% for e in events %}
      <tr>
        <td>{{ e.unit }}</td>
        <td>{{ e.device_name }}</td>
        <td>{{ e.type }}</td>
        <td>{{ e.start_text }}</td>
        <td class="{{ 'open' if not e.ended_at }}">{{ e.end_text }}</td>
        <td>{{ e.duration_text }}</td>
        <td>{{ e.peak_text }}</td>
      </tr>
      {% else %}
      <tr><td colspan="7">No events yet.</td></tr>
      {% endfor %}
    </tbody>
  </table>
</body>
</html>
"""


def open_db(path, nodes):
    """Use the same SQLite file as the buffer. Reopens events left open by a restart."""
    global _conn
    _conn = sqlite3.connect(path, check_same_thread=False)
    _conn.row_factory = sqlite3.Row
    _conn.execute(
        """
        CREATE TABLE IF NOT EXISTS events (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            node_id INTEGER NOT NULL,
            device_name TEXT NOT NULL,
            unit TEXT NOT NULL,
            type TEXT NOT NULL,
            started_at REAL NOT NULL,
            ended_at REAL,
            peak REAL
        )
        """
    )
    _conn.commit()
    for node_id, info in nodes.items():
        _nodes[node_id] = {
            "info": info,
            "temp_delay_s": DEFAULT_TEMP_DELAY_S,
            "door_max_s": DEFAULT_DOOR_MAX_S,
            "temp_since": None,
            "door_since": None,
            "open": {},  # event type -> event id
        }
    # events still open from the last run stay open until the condition clears
    for row in _conn.execute("SELECT id, node_id, type FROM events WHERE ended_at IS NULL"):
        if row["node_id"] in _nodes:
            _nodes[row["node_id"]]["open"][row["type"]] = row["id"]


def set_delays(node_id, temp_delay_s=None, door_max_s=None):
    """Keep the same alarm delays as CoreIOT."""
    node = _nodes.get(node_id)
    if node is None:
        return
    if temp_delay_s is not None:
        node["temp_delay_s"] = int(temp_delay_s)
    if door_max_s is not None:
        node["door_max_s"] = int(door_max_s)


def check_reading(record, now_s):
    """Run the event logic on one reading (telemetry or door_event)."""
    node_id = record["node_id"]
    node = _nodes.get(node_id)
    if node is None:
        return

    _close(node, "offline", now_s)

    if not record["sensor_ok"]:
        _start(node, node_id, "sensor_fault", None, now_s)
    else:
        _close(node, "sensor_fault", now_s)
        temp = record["temperature"]
        if temp is not None and temp > record["temp_max"]:
            if node["temp_since"] is None:
                node["temp_since"] = now_s
            # the alarm starts after the delay, but the event starts when it went over
            if now_s - node["temp_since"] >= node["temp_delay_s"]:
                _start(node, node_id, "temp_high", temp, node["temp_since"])
        elif temp is not None:
            node["temp_since"] = None
            _close(node, "temp_high", now_s)

    if record["door_open"]:
        if node["door_since"] is None:
            node["door_since"] = now_s
        open_s = now_s - node["door_since"]
        if open_s >= node["door_max_s"]:
            _start(node, node_id, "door_open", open_s, node["door_since"])
    else:
        node["door_since"] = None
        _close(node, "door_open", now_s)


def node_offline(node_id, now_s):
    """Called by liveness after 90 s without data. The next reading closes it."""
    node = _nodes.get(node_id)
    if node is not None:
        _start(node, node_id, "offline", None, now_s)


def check_ai(node_id, ai_event, score, now_s):
    """T09 calls this every window. ai_event is None when the window is normal."""
    node = _nodes.get(node_id)
    if node is None:
        return
    for kind in list(node["open"]):
        if kind.startswith("ai_") and kind != f"ai_{ai_event}":
            _close(node, kind, now_s)
    if ai_event:
        _start(node, node_id, f"ai_{ai_event}", score, now_s)


def open_event(node_id, event_type, value, started_at):
    """Start an event and return its id."""
    info = _nodes[node_id]["info"]
    with _lock:
        cur = _conn.execute(
            "INSERT INTO events (node_id, device_name, unit, type, started_at, peak) "
            "VALUES (?, ?, ?, ?, ?, ?)",
            (node_id, info["device_name"], info["unit"], event_type, started_at, value),
        )
        _conn.commit()
    print(f"event start {info['device_name']} {event_type}", flush=True)
    return cur.lastrowid


def note_peak(event_id, value):
    """Keep the peak value seen while the event is open."""
    if value is None:
        return
    with _lock:
        _conn.execute(
            "UPDATE events SET peak = ? WHERE id = ? AND (peak IS NULL OR peak < ?)",
            (value, event_id, value),
        )
        _conn.commit()


def close_event(event_id, ended_at):
    """Close the event."""
    with _lock:
        _conn.execute("UPDATE events SET ended_at = ? WHERE id = ?", (ended_at, event_id))
        _conn.commit()


def list_events(limit=200):
    """Newest first."""
    with _lock:
        rows = _conn.execute(
            "SELECT * FROM events ORDER BY started_at DESC LIMIT ?", (limit,)
        ).fetchall()
    return [dict(row) for row in rows]


def export_csv():
    """Return the event list as CSV text."""
    out = io.StringIO()
    writer = csv.writer(out)
    writer.writerow(["unit", "device", "type", "start", "end", "duration_s", "peak"])
    for e in reversed(list_events(limit=100000)):
        duration = round(e["ended_at"] - e["started_at"]) if e["ended_at"] else ""
        writer.writerow(
            [
                e["unit"],
                e["device_name"],
                e["type"],
                _fmt_time(e["started_at"]),
                _fmt_time(e["ended_at"]) if e["ended_at"] else "",
                duration,
                "" if e["peak"] is None else round(e["peak"], 2),
            ]
        )
    return out.getvalue()


def register(app):
    """Add /events and /events.csv to the Flask app."""

    @app.get("/events")
    def events_page():
        rows = []
        now = datetime.now().timestamp()
        for e in list_events():
            end = e["ended_at"] or now
            rows.append(
                {
                    **e,
                    "start_text": _fmt_time(e["started_at"]),
                    "end_text": _fmt_time(e["ended_at"]) if e["ended_at"] else "ongoing",
                    "duration_text": _fmt_duration(end - e["started_at"]),
                    "peak_text": _fmt_peak(e["type"], e["peak"]),
                }
            )
        return render_template_string(_PAGE, events=rows)

    @app.get("/events.csv")
    def events_csv():
        return Response(
            export_csv(),
            mimetype="text/csv",
            headers={"Content-Disposition": "attachment; filename=events.csv"},
        )


def _start(node, node_id, event_type, value, started_at):
    event_id = node["open"].get(event_type)
    if event_id is None:
        node["open"][event_type] = open_event(node_id, event_type, value, started_at)
    else:
        note_peak(event_id, value)


def _close(node, event_type, now_s):
    event_id = node["open"].pop(event_type, None)
    if event_id is not None:
        close_event(event_id, now_s)
        print(f"event end {node['info']['device_name']} {event_type}", flush=True)


def _fmt_time(ts):
    return datetime.fromtimestamp(ts).strftime("%Y-%m-%d %H:%M:%S")


def _fmt_duration(seconds):
    seconds = int(seconds)
    if seconds < 60:
        return f"{seconds} s"
    return f"{seconds // 60} min {seconds % 60} s"


def _fmt_peak(event_type, peak):
    if peak is None:
        return "—"
    if event_type == "temp_high":
        return f"{peak:.1f} °C"
    if event_type == "door_open":
        return f"{int(peak)} s open"
    return f"{peak:.2f}"
