"""FR4, T08. Parse JSON lines from the receiver and map node_id to a device name."""


def load_nodes(path):
    """TODO: read nodes.yaml and return node_id -> device_name."""
    raise NotImplementedError("serial_reader.load_nodes is not implemented")


def parse_line(line, nodes):
    """TODO: validate one JSON object and attach the CoreIOT device name.

    Telemetry fields: node_id, type, temperature, humidity, door_open,
    sensor_ok, seq, rssi, temp_max, fw_build.
    """
    raise NotImplementedError("serial_reader.parse_line is not implemented")
