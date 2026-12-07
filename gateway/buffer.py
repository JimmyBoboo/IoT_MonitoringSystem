"""T08, NFR2. Store readings in SQLite.

log_reading() keeps every reading for the T09 training log.

The upload queue holds telemetry that could not reach CoreIOT. Each row keeps
its original timestamp. When the link returns, the gateway replays the rows
oldest first with backfill:true, and deletes them once CoreIOT has them.
The queue survives a gateway restart.
"""

import json
import sqlite3
from pathlib import Path

# About 2 days for 2 nodes at one reading per 5 s. Oldest rows go first.
MAX_QUEUED = 100_000

_conn = None


def open_db(path):
    """Create the readings table used as the local training log."""
    global _conn
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    _conn = sqlite3.connect(path)
    _conn.row_factory = sqlite3.Row
    _conn.execute(
        """
        CREATE TABLE IF NOT EXISTS readings (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            ts_ms INTEGER NOT NULL,
            node_id INTEGER NOT NULL,
            device_name TEXT NOT NULL,
            temperature REAL,
            humidity REAL,
            door_open INTEGER,
            sensor_ok INTEGER,
            seq INTEGER,
            rssi INTEGER,
            temp_max REAL,
            fw_build INTEGER
        )
        """
    )
    _conn.execute(
        """
        CREATE TABLE IF NOT EXISTS upload_queue (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            ts_ms INTEGER NOT NULL,
            device_name TEXT NOT NULL,
            values_json TEXT NOT NULL
        )
        """
    )
    _conn.commit()
    return _conn


def log_reading(record, timestamp_ms):
    """Store one reading with its original timestamp."""
    if _conn is None:
        raise RuntimeError("buffer.open_db has not been called")
    _conn.execute(
        """
        INSERT INTO readings (
            ts_ms, node_id, device_name, temperature, humidity,
            door_open, sensor_ok, seq, rssi, temp_max, fw_build
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        """,
        (
            int(timestamp_ms),
            record["node_id"],
            record["device_name"],
            record["temperature"],
            record["humidity"],
            1 if record["door_open"] else 0,
            1 if record["sensor_ok"] else 0,
            record["seq"],
            record["rssi"],
            record["temp_max"],
            record["fw_build"],
        ),
    )
    _conn.commit()


def readings_for(node_id, since_ms, until_ms=None):
    """Logged readings for one node as (ts_s, temperature, door_open), oldest first."""
    _require_db()
    until_ms = until_ms if until_ms is not None else 2**62
    rows = _conn.execute(
        "SELECT ts_ms, temperature, door_open FROM readings "
        "WHERE node_id = ? AND ts_ms >= ? AND ts_ms < ? ORDER BY ts_ms",
        (node_id, int(since_ms), int(until_ms)),
    ).fetchall()
    return [(row["ts_ms"] / 1000.0, row["temperature"], bool(row["door_open"])) for row in rows]


def enqueue_reading(device_name, values, timestamp_ms):
    """Store one telemetry point that could not be sent, with its original timestamp."""
    _require_db()
    _conn.execute(
        "INSERT INTO upload_queue (ts_ms, device_name, values_json) VALUES (?, ?, ?)",
        (int(timestamp_ms), device_name, json.dumps(values, separators=(",", ":"))),
    )
    _conn.execute(
        """
        DELETE FROM upload_queue WHERE id <= (
            SELECT MAX(id) - ? FROM upload_queue
        )
        """,
        (MAX_QUEUED,),
    )
    _conn.commit()


def pending_readings(limit=50):
    """Return up to limit queued points, oldest first.

    Each item: {"id", "ts_ms", "device_name", "values"}.
    """
    _require_db()
    rows = _conn.execute(
        "SELECT id, ts_ms, device_name, values_json FROM upload_queue ORDER BY id LIMIT ?",
        (int(limit),),
    ).fetchall()
    return [
        {
            "id": row["id"],
            "ts_ms": row["ts_ms"],
            "device_name": row["device_name"],
            "values": json.loads(row["values_json"]),
        }
        for row in rows
    ]


def mark_uploaded(ids):
    """Delete queued points that CoreIOT has confirmed."""
    _require_db()
    ids = list(ids)
    if not ids:
        return
    _conn.executemany("DELETE FROM upload_queue WHERE id = ?", [(i,) for i in ids])
    _conn.commit()


def pending_count():
    """Number of points still waiting for upload."""
    _require_db()
    return _conn.execute("SELECT COUNT(*) FROM upload_queue").fetchone()[0]


def _require_db():
    if _conn is None:
        raise RuntimeError("buffer.open_db has not been called")
