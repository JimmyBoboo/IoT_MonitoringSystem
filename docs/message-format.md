# Message format

Frozen from Tech Spec v2, section 6. Node firmware and the gateway share this contract. Device names and telemetry keys are the same from the node to the dashboard. Do not add a mapping layer.

Confirm the MQTT topic names against CoreIOT before treating them as final. They follow the ThingsBoard Gateway MQTT API.

## Naming

The receiver stores the MAC address per `node_id`. The gateway stores the CoreIOT device name per `node_id` in `gateway/nodes.yaml`.

| node_id | CoreIOT device name | Unit | Default temp_max |
| --- | --- | --- | --- |
| 1 | fridge-1 | Refrigerator | 5.0 °C |
| 2 | freezer-1 | Freezer | −15.0 °C |

Demo delays: `temp_delay_s` = 15, `door_max_s` = 20. Operating values stated in the report: 300 and 120.

## Uplink: node to receiver

ESP-NOW, 20 bytes, packed.

```c
typedef struct __attribute__((packed)) {
    uint8_t node_id;       // 1 = fridge-1, 2 = freezer-1
    uint8_t msg_type;      // 0 telemetry, 1 door event, 2 command ack, 3 config report
    int16_t temp_c_x10;    // 0.1 °C, e.g. -182 = -18.2 °C
    uint16_t hum_x10;      // 0.1 %RH
    uint8_t door_open;     // 0 closed, 1 open
    uint8_t status;        // bit0 sensor_ok, bit1 wifi_up, bit2 local_alarm
    uint32_t seq;          // sequence number; for an ack, the cmd_seq it confirms
    uint32_t uptime_s;
    int16_t temp_max_x10;  // threshold the node is using now
    uint16_t fw_build;     // firmware build number
} node_msg_t;
```

## Downlink: receiver to node

ESP-NOW, 12 bytes, packed.

```c
typedef struct __attribute__((packed)) {
    uint8_t node_id;
    uint8_t cmd;            // 1 set_config, 2 silence_alarm, 3 start_ota, 4 ping
    int16_t temp_max_x10;
    uint16_t temp_delay_s;
    uint16_t door_max_s;
    uint32_t cmd_seq;       // echoed back in the ack
} node_cmd_t;
```

## Serial line: receiver and gateway

JSON, one object per line, 115200 baud. The receiver adds `rssi`.

Telemetry, receiver to gateway:

```json
{"node_id":1,"type":"telemetry","temperature":4.2,"humidity":61.5,"door_open":false,"sensor_ok":true,"seq":1042,"rssi":-58,"temp_max":5.0,"fw_build":3}
```

Command, gateway to receiver:

```json
{"node_id":1,"cmd":"set_config","temp_max":5.0,"temp_delay_s":300,"door_max_s":120,"cmd_seq":77}
```

Command names: `set_config`, `silence_alarm`, `start_ota`, `ping`.

## CoreIOT keys

| Kind | Keys | Written by |
| --- | --- | --- |
| Telemetry | `temperature`, `humidity`, `door_open`, `sensor_ok`, `rssi`, `seq`, `anomaly_score`, `ai_event` | Gateway |
| Shared attributes (source of truth) | `temp_max`, `temp_delay_s`, `door_max_s` | CoreIOT dashboard or RuleChain |
| Client attributes | `temp_max_req` (local change request), `fw_build`, `fw_state` | Gateway, on behalf of the node |

`ai_event` values defined by the spec: `slow_recovery`, `unusual_door_pattern`.

## MQTT topics (Gateway API)

| Direction | Topic | Content |
| --- | --- | --- |
| Gateway to CoreIOT | `v1/gateway/connect`, `v1/gateway/disconnect` | Node comes online or goes offline |
| Gateway to CoreIOT | `v1/gateway/telemetry` | Telemetry per node, keyed by device name |
| Gateway to CoreIOT | `v1/gateway/attributes` | Client attributes per node |
| CoreIOT to gateway | `v1/gateway/attributes` | Shared attribute updates (thresholds, OTA notice) |
| CoreIOT to gateway | `v1/gateway/rpc` | Commands for a node (silence alarm) |

A node is marked offline after 3 missed intervals (90 s). The gateway then publishes `v1/gateway/disconnect`.
