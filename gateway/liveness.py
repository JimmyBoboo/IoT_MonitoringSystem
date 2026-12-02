"""T08. Mark a node offline after 3 missed intervals (90 s).

The gateway then publishes v1/gateway/disconnect. CoreIOT raises an inactivity alarm.
"""

OFFLINE_AFTER_S = 90


def note_reading(node_id, now_s):
    """TODO: remember the last time this node was heard."""
    raise NotImplementedError("liveness.note_reading is not implemented")


def nodes_to_disconnect(now_s):
    """TODO: return node ids silent for OFFLINE_AFTER_S seconds."""
    raise NotImplementedError("liveness.nodes_to_disconnect is not implemented")
