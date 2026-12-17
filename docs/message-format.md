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

## Extensions (Member A, 6 December 2026, for Member B to review)

The frozen section above defines only the telemetry line and the command line. The receiver firmware now also prints the lines below. The gateway must **ignore lines whose `type` it does not handle**, and lines without `node_id`.

The binary structs are unchanged: 20 and 12 bytes. Both firmware projects now include one shared copy at `firmware/common/include/protocol.h`.

### Receiver to gateway

| `type` | Example | Meaning |
| --- | --- | --- |
| `telemetry` | as above | Periodic reading. While over the threshold, door open, or local alarm on, it comes every 5 s instead of 30 s |
| `door_event` | same keys as `telemetry` | Sent at once on every debounced door change. Treat it like telemetry |
| `ack` | `{"node_id":1,"type":"ack","cmd_seq":77,"ok":true,"temp_max":5.0,"fw_build":3,"rssi":-58}` | The node handled command `cmd_seq`. `ok:false` = refused (out of range, unknown command; status bit 7). `temp_max` is the value now in use |
| `config_report` | `{"node_id":1,"type":"config_report","temp_max":4.0,"local_request":true,"seq":1050,"fw_build":3,"rssi":-58}` | `temp_max` was changed **locally** (node web page or console) and CoreIOT has not confirmed it yet. Publish it as client attribute `temp_max_req` only when `local_request` is true. The node repeats it every 5 s for a minute, then every 30 s, until a `set_config` arrives |
| `cmd_status` | `{"type":"cmd_status","node_id":1,"cmd_seq":77,"delivered":true,"attempts":1}` | Radio-level result of sending a command line. `delivered:false` after 4 attempts. A parse error has `"error"` |
| `receiver` | `{"type":"receiver","event":"boot","mac":"…","channel":9}`, `"event":"stats"`, `"warning"`, `"unknown_sender"` | Diagnostics. Log them, do not publish |

When the SHT30 fails, `sensor_ok` is `false` and `temperature` and `humidity` are **`null`** (not 0.0). The gateway should skip null values when publishing telemetry.

### Gateway to receiver: `set_config` with partial fields

Any of `temp_max`, `temp_delay_s`, `door_max_s` may be left out (or `null`); the node then keeps its current value. Ranges: `temp_max` −30.0 to 15.0 °C, the two delays 5 to 3600 s. An out-of-range line is refused by the receiver (`cmd_status` with `"error":"out_of_range"`). If one still reaches the node, the node acks it with `"ok":false` and changes nothing.

### Rules that keep the threshold sync from looping

1. CoreIOT shared `temp_max` changes → gateway sends `set_config` → node applies → **ack only**.
2. Local change on the node → node stores it as **pending** (flash, survives a reboot, status bit 3) and sends `config_report` with `local_request:true` → gateway publishes client attribute `temp_max_req` → RuleChain saves shared `temp_max` **every time**, also when unchanged → CoreIOT pushes it → gateway sends `set_config` → the node clears pending and only acks.
3. The node never sends a `config_report` in answer to `set_config`, so step 2 ends after one round, even with repeated reports. Whatever `set_config` carries wins: CoreIOT is the source of truth.

### Status bits (byte `status`)

| Bit | Meaning |
| --- | --- |
| 0 | `sensor_ok` |
| 1 | STA WiFi up |
| 2 | local alarm (LED/buzzer) on |
| 3 | local threshold change pending CoreIOT confirmation |
| 4–6 | reserved |
| 7 | only in an ack: command refused (`ok:false`) |

### Buffered data and liveness (gateway → CoreIOT)

- Readings replayed from the SQLite buffer after an outage keep their original `ts` and carry `"backfill": true`. RuleChain stores them but does not use them for alarms or breach timers.
- After 90 s without data the gateway publishes `{"node_online": false}` for that node, and `{"node_online": true}` when it is heard again. RuleChain raises and clears `NodeOffline` from these, so TC9 does not depend on CoreIOT's own inactivity check (which is also wired, as a backup).

### Commands and acks

- Wait for `{"type":"ack","cmd_seq":N}`, at most 2 s. Then resend **the same `cmd_seq`** once. The node recognises a repeated `cmd_seq` and acks again without running the command twice (important for `start_ota`).
- `ping` is acked and does nothing else, so the gateway can use it as a liveness probe.

### Gateway and CoreIOT

- `v1/gateway/connect` must carry the profile: `{"device":"fridge-1","type":"cold-unit"}`. The rule chain (T12) and the OTA package (T14) are attached to the profile `cold-unit`.
- After `v1/gateway/disconnect`, CoreIOT stops routing attributes and RPC for that device. Send `connect` again as soon as the node is heard.
- **OTA notice:** CoreIOT pushes `fw_title`, `fw_version`, `fw_size`, `fw_checksum`, `fw_checksum_algorithm` as shared attributes. If `fw_title` is `cold-unit-node` and `fw_version` differs from the node's `fw_build`, send `{"node_id":N,"cmd":"start_ota","cmd_seq":M}`. The node downloads with its own token and posts `fw_state` telemetry straight to CoreIOT, so the gateway does not relay `fw_state`.
