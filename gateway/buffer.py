"""T08, NFR2. Store readings in SQLite.

log_reading() keeps every reading for the T09 training log.
enqueue_reading() and pending_readings() are the offline upload queue (part 3).
"""

import sqlite3
from pathlib import Path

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


def enqueue_reading(record):
    """TODO: store one reading with its original timestamp when MQTT is down."""
    raise NotImplementedError("buffer.enqueue_reading is not implemented")


def pending_readings():
    """TODO: return readings that have not been uploaded yet."""
    raise NotImplementedError("buffer.pending_readings is not implemented")
