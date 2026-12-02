"""T08, FR4, FR5. One paho-mqtt connection with the gateway token.

Topics, to be confirmed on CoreIOT:
  v1/gateway/connect
  v1/gateway/disconnect
  v1/gateway/telemetry
  v1/gateway/attributes
  v1/gateway/rpc
"""


def connect():
    """TODO: connect to app.coreiot.io:1883 with the gateway access token."""
    raise NotImplementedError("coreiot_client.connect is not implemented")


def publish_telemetry(device_name, values, timestamp_ms=None):
    """TODO: publish telemetry keyed by device name. Keep timestamp_ms when set."""
    raise NotImplementedError("coreiot_client.publish_telemetry is not implemented")


def publish_client_attributes(device_name, attributes):
    """TODO: publish temp_max_req, fw_build, and fw_state for one node."""
    raise NotImplementedError("coreiot_client.publish_client_attributes is not implemented")


def publish_connect(device_name):
    """TODO: mark a sub-device online."""
    raise NotImplementedError("coreiot_client.publish_connect is not implemented")


def publish_disconnect(device_name):
    """TODO: mark a sub-device offline."""
    raise NotImplementedError("coreiot_client.publish_disconnect is not implemented")
