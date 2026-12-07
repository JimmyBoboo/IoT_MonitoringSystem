"""T08. Mark a node offline after 3 missed intervals (90 s).

The gateway then publishes v1/gateway/disconnect. CoreIOT raises an inactivity alarm.
Each silent node is reported once. The next reading clears that mark.
"""

OFFLINE_AFTER_S = 90

_last_seen = {}
_reported = set()


def note_reading(node_id, now_s):
    """Remember the last time this node was heard."""
    _last_seen[node_id] = now_s
    _reported.discard(node_id)


def nodes_to_disconnect(now_s):
    """Return node ids silent for OFFLINE_AFTER_S seconds.

    The returned ids are marked so a later call does not repeat them until
    note_reading() hears the node again.
    """
    due = []
    for node_id, seen in _last_seen.items():
        if node_id in _reported:
            continue
        if now_s - seen >= OFFLINE_AFTER_S:
            due.append(node_id)
    for node_id in due:
        _reported.add(node_id)
    return due
