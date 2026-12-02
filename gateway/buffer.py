"""T08, NFR2. Store readings in SQLite while CoreIOT is unreachable.

Upload them with their original timestamps when the link returns.
Offline panel edits are queued here and synced on reconnect.
"""


def open_db(path):
    """TODO: create the readings and pending-commands tables."""
    raise NotImplementedError("buffer.open_db is not implemented")


def enqueue_reading(record):
    """TODO: store one reading with its original timestamp."""
    raise NotImplementedError("buffer.enqueue_reading is not implemented")


def pending_readings():
    """TODO: return readings that have not been uploaded yet."""
    raise NotImplementedError("buffer.pending_readings is not implemented")
