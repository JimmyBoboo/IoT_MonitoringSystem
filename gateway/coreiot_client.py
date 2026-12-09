"""T08, FR4, FR5. One paho-mqtt connection with the gateway token.

Topics, confirmed against the ThingsBoard Gateway MQTT API. Probe them on
CoreIOT before relying on a live dashboard:

  v1/gateway/connect
  v1/gateway/disconnect
  v1/gateway/telemetry
  v1/gateway/attributes
  v1/gateway/rpc
  v1/gateway/attributes/request, v1/gateway/attributes/response
"""

import json
import os
import threading

import paho.mqtt.client as mqtt

TOPIC_CONNECT = "v1/gateway/connect"
TOPIC_DISCONNECT = "v1/gateway/disconnect"
TOPIC_TELEMETRY = "v1/gateway/telemetry"
TOPIC_ATTRIBUTES = "v1/gateway/attributes"
TOPIC_RPC = "v1/gateway/rpc"
TOPIC_ATTR_REQUEST = "v1/gateway/attributes/request"
TOPIC_ATTR_RESPONSE = "v1/gateway/attributes/response"

DEVICE_TYPE = "cold-unit"

_client = None
_connected = threading.Event()
_connect_error = None
_inbox_lock = threading.Lock()
_last_attributes = None
_last_rpc = None
_on_attributes = None  # fn(device_name, data)
_on_rpc = None  # fn(device_name, rpc_id, method, params)
_request_id = 0
_requests = {}  # request id -> (device_name, key) for single-key requests


class OfflineError(RuntimeError):
    """CoreIOT is not reachable right now. The caller should buffer the data."""


def connect(host=None, port=None, token=None, keep_trying=False):
    """Connect to CoreIOT with the gateway access token and subscribe.

    paho reconnects by itself after the link drops (1 s, doubling up to 30 s).
    keep_trying=True: if there is no CONNACK within 10 s (no network at
    start-up), return anyway and let paho keep trying in the background.
    A rejected token always raises.
    """
    global _client, _connect_error
    host = host or os.environ.get("COREIOT_HOST", "app.coreiot.io")
    port = int(port or os.environ.get("COREIOT_PORT", "1883"))
    token = token if token is not None else os.environ.get("GATEWAY_TOKEN", "")
    if not token or token == "replace-me":
        raise RuntimeError("GATEWAY_TOKEN is not set")

    _connected.clear()
    _connect_error = None
    client = mqtt.Client(
        mqtt.CallbackAPIVersion.VERSION2,
        client_id=f"cold-gateway-{os.getpid()}",
    )
    client.username_pw_set(token)
    client.on_connect = _on_connect
    client.on_message = _on_message
    client.on_disconnect = _on_disconnect
    client.reconnect_delay_set(min_delay=1, max_delay=30)
    client.connect_async(host, port, keepalive=60)
    client.loop_start()
    _client = client
    try:
        if not _connected.wait(10):
            if keep_trying:
                print(f"no CONNACK from {host}:{port} yet; retrying in the background", flush=True)
                return client
            raise TimeoutError(f"no CONNACK from {host}:{port} within 10 s")
        if _connect_error:
            raise ConnectionError(_connect_error)
    except Exception:
        client.loop_stop()
        client.disconnect()
        _client = None
        raise
    return client


def is_connected():
    """True while the MQTT link to CoreIOT is up."""
    return _client is not None and _client.is_connected()


def publish_telemetry_batch(device_name, points, backfill=False):
    """Publish several telemetry points for one device in one message.

    points: list of (timestamp_ms, values). Used to replay the offline buffer.
    """
    out = []
    for timestamp_ms, values in points:
        values = {key: value for key, value in values.items() if value is not None}
        if backfill:
            values["backfill"] = True
        if values:
            out.append({"ts": int(timestamp_ms), "values": values})
    if out:
        _publish(TOPIC_TELEMETRY, {device_name: out})


def publish_telemetry(device_name, values, timestamp_ms=None, backfill=False):
    """Publish telemetry keyed by device name. Keep timestamp_ms when set.

    Keys whose value is None are left out: after a sensor failure the receiver
    sends temperature and humidity as null, and CoreIOT should keep the last
    real value instead of storing an empty point.

    backfill=True marks readings replayed from the SQLite buffer after an
    outage. RuleChain stores them as history but does not use them for alarms.
    """
    values = {key: value for key, value in values.items() if value is not None}
    if backfill:
        values["backfill"] = True
    if not values:
        return
    point = {"values": values}
    if timestamp_ms is not None:
        point["ts"] = int(timestamp_ms)
    _publish(TOPIC_TELEMETRY, {device_name: [point]})


def publish_client_attributes(device_name, attributes):
    """Publish temp_max_req, fw_build, and fw_state for one node."""
    _publish(TOPIC_ATTRIBUTES, {device_name: attributes})


def publish_connect(device_name):
    """Mark a sub-device online."""
    _publish(TOPIC_CONNECT, {"device": device_name, "type": DEVICE_TYPE})


def publish_disconnect(device_name):
    """Mark a sub-device offline."""
    _publish(TOPIC_DISCONNECT, {"device": device_name})


def set_handlers(on_attributes=None, on_rpc=None):
    """Called from the paho thread for shared-attribute updates and RPC requests."""
    global _on_attributes, _on_rpc
    _on_attributes = on_attributes
    _on_rpc = on_rpc


def request_shared_attributes(device_name, keys):
    """Ask CoreIOT for the current shared attributes of one node.

    One request per key: the single-key form ("key") works on every
    ThingsBoard version, the list form ("keys") does not. Each answer arrives
    on v1/gateway/attributes/response and goes to the same on_attributes
    handler as a pushed update. A key that is not set on the device gets no
    value back, so nothing is sent to the node for it.
    """
    global _request_id
    for key in keys:
        with _inbox_lock:
            _request_id += 1
            request_id = _request_id
            _requests[request_id] = (device_name, key)
            for old in [rid for rid in _requests if rid < request_id - 100]:
                del _requests[old]
        _publish(
            TOPIC_ATTR_REQUEST,
            {"id": request_id, "device": device_name, "client": False, "key": key},
        )
    print(f"v1/gateway/attributes/request {device_name} {','.join(keys)}", flush=True)


def reply_rpc(device_name, rpc_id, data):
    """Answer a server-side RPC for one node."""
    _publish(TOPIC_RPC, {"device": device_name, "id": rpc_id, "data": data})


def last_attributes():
    """Return the last shared-attribute payload, or None."""
    with _inbox_lock:
        return _last_attributes


def last_rpc():
    """Return the last RPC payload, or None."""
    with _inbox_lock:
        return _last_rpc


def _on_connect(client, userdata, flags, reason_code, properties):
    global _connect_error
    print(f"CONNACK {reason_code}", flush=True)
    if reason_code == 0:
        client.subscribe(TOPIC_ATTRIBUTES)
        client.subscribe(TOPIC_RPC)
        client.subscribe(TOPIC_ATTR_RESPONSE)
        _connected.set()
        return
    _connect_error = f"CONNACK rejected: {reason_code}"
    _connected.set()


def _on_disconnect(client, userdata, flags, reason_code, properties):
    print(f"CoreIOT link down ({reason_code}); paho reconnects by itself", flush=True)


def _on_message(client, userdata, message):
    global _last_attributes, _last_rpc
    payload = message.payload.decode("utf-8", errors="replace")
    print(f"{message.topic} {payload}", flush=True)
    with _inbox_lock:
        if message.topic == TOPIC_ATTRIBUTES:
            _last_attributes = payload
        elif message.topic == TOPIC_RPC:
            _last_rpc = payload
    try:
        _dispatch(message.topic, json.loads(payload))
    except Exception as exc:  # never let a bad message stop the paho thread
        print(f"cannot handle {message.topic} ({exc})", flush=True)


def _dispatch(topic, body):
    if not isinstance(body, dict):
        return
    device = body.get("device")
    if topic == TOPIC_ATTRIBUTES and _on_attributes:
        # {"device": "fridge-1", "data": {"temp_max": 4.0}}
        _on_attributes(device, body.get("data") or {})
    elif topic == TOPIC_ATTR_RESPONSE and _on_attributes:
        # Single key: {"id": 1, "device": "fridge-1", "value": 5.0}
        # Several keys: {"id": 1, "device": "fridge-1", "values": {...}}
        with _inbox_lock:
            requested = _requests.pop(body.get("id"), None)
        values = body.get("values")
        if values is None and "value" in body:
            value = body["value"]
            if isinstance(value, dict):
                values = value
            elif requested is not None:
                values = {requested[1]: value}
        if isinstance(values, dict) and values:
            _on_attributes(device or (requested and requested[0]), values)
        elif requested is not None:
            print(f"{requested[0]}: shared attribute {requested[1]} is not set in CoreIOT", flush=True)
    elif topic == TOPIC_RPC and _on_rpc:
        # {"device": "fridge-1", "data": {"id": 1, "method": "silence_alarm", "params": {}}}
        data = body.get("data") or {}
        if "method" not in data:
            return  # not a request (for example our own reply)
        _on_rpc(device, data.get("id"), data.get("method"), data.get("params"))


def _publish(topic, payload):
    if _client is None:
        raise RuntimeError("coreiot_client.connect has not been called")
    # Check first: paho would otherwise keep a QoS 1 message in its own queue
    # and send it after the reconnect, next to the copy in our SQLite buffer.
    if not _client.is_connected():
        raise OfflineError(f"publish {topic}: CoreIOT is offline")
    data = json.dumps(payload, separators=(",", ":"))
    info = _client.publish(topic, data, qos=1)
    if info.rc != mqtt.MQTT_ERR_SUCCESS:
        raise OfflineError(f"publish {topic} failed: {mqtt.error_string(info.rc)}")
    info.wait_for_publish(timeout=10)
    if not info.is_published():
        raise OfflineError(f"publish {topic}: no PUBACK within 10 s")
