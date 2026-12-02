"""N06 bonus. Event page, separate from the T10 panel.

Own logic: open an event when an alarm or ai_event starts, track the peak value,
and close it when the alarm clears. Each event stores unit, type, start, end, and peak.
The list exports to CSV.
"""


def open_event(unit, event_type, value, started_at):
    """TODO: start an event."""
    raise NotImplementedError("events.open_event is not implemented")


def note_peak(event_id, value):
    """TODO: keep the peak value seen while the event is open."""
    raise NotImplementedError("events.note_peak is not implemented")


def close_event(event_id, ended_at):
    """TODO: close the event."""
    raise NotImplementedError("events.close_event is not implemented")


def export_csv():
    """TODO: return the event list as CSV text."""
    raise NotImplementedError("events.export_csv is not implemented")
