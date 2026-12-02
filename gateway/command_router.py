"""FR5, T08. Turn shared-attribute updates and RPC into serial command lines.

Wait for the ack with the same cmd_seq, retry once, then report failure.
Commands: set_config, silence_alarm, start_ota, ping.
"""


def next_cmd_seq():
    """TODO: return the next cmd_seq."""
    raise NotImplementedError("command_router.next_cmd_seq is not implemented")


def build_command(node_id, cmd, temp_max, temp_delay_s, door_max_s, cmd_seq):
    """TODO: return one JSON command line for the receiver."""
    raise NotImplementedError("command_router.build_command is not implemented")


def on_ack(cmd_seq):
    """TODO: match an ack to the outstanding command."""
    raise NotImplementedError("command_router.on_ack is not implemented")
