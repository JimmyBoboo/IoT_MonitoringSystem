# CHAPTER 2. SYSTEM ANALYSIS

> Draft by Member A for the report template (IoTReport_Template.docx), 6 December 2026.
> Feature codes F01–F14 are the functional requirements FR1–FR14 of Tech Spec v2. Keep them identical to Table 1.1 in Chapter 1 (Member B).
> Reference numbers follow `docs/report/references.md`. Renumber them once Chapter 1 fixes the order.
> `[Figure]` marks where an image goes.

This chapter turns the features of Section 1.4 into an architecture and a set of technology choices. Every choice is mapped to the technology elements of the course announcement (T01–T15, N01–N07) [1].

## 2.1. Overall Architecture

The system uses the **IoT Gateway model**. Two sensor nodes send their readings over ESP-NOW to a receiver board. The receiver passes them over USB to a Python gateway on a PC. The gateway is the only component that talks to CoreIOT over MQTT, and it sends commands back down the same path (Figure 2.1).

`[Figure 2.1. Overall system architecture: the five-layer diagram from the Tech Spec, with protocols on each link]`

| Link | Protocol | Direction | Content |
| --- | --- | --- | --- |
| Node → receiver | ESP-NOW, encrypted, channel 6 | both | 20-byte `node_msg_t` up, 12-byte `node_cmd_t` down |
| Receiver ↔ gateway | USB CDC serial, 115200 baud | both | one JSON object per line |
| Gateway ↔ CoreIOT | MQTT 1883, Gateway API [4] | both | telemetry and client attributes up; shared attributes and RPC down |
| Node → router → CoreIOT | WiFi + HTTP device API [5] | both | only OTA download and `fw_state` reports (T14) |
| Phone → node | WiFi (node AP or router) + HTTP | both | node web page (T07) |
| CoreIOT → staff | HTTPS, Telegram Bot API [9] | down | alarm notifications (T13) |

**Why the gateway model rather than the direct model.**

1. **Radio conditions.** Each node sits next to a metal cold unit, where WiFi to a distant router is unreliable. ESP-NOW needs no association with an access point and sends small packets with a MAC-layer acknowledgement [2].
2. **Local operation.** With the gateway, monitoring, local control and buffering keep working when the internet is down (NFR2, NFR3).
3. **Grading.** The gateway lets the group implement T08, T09 and T10, which the direct model cannot.

The direct model would be simpler, with one MQTT client per node, but every node would then depend on the router and on the internet.

## 2.2. Functional Decomposition

Each feature splits into acquisition, processing, transmission, storage, display and control (Figure 2.2).

`[Figure 2.2. Functional decomposition tree: one branch per feature group below]`

| Feature | Acquisition | Processing | Transmission | Storage | Display / control |
| --- | --- | --- | --- | --- | --- |
| F01 measure | SHT30 every 5 s, reed switch on interrupt | CRC check, 50 ms debounce, ×10 integer encoding | telemetry every 30 s (5 s while over the limit or door open), door event at once | — | node serial, web page |
| F02 radio link | — | encryption (PMK/LMK), 3 retries | ESP-NOW unicast | — | receiver statistics |
| F09 alarms | telemetry with timestamp | delay windows in RuleChain | MQTT → CoreIOT | alarm records, breach timers (server attributes) | alarm widget |
| F10 notification | alarm created / cleared | message text | Telegram Bot API | Telegram chat | phone |
| F11 OTA | package on CoreIOT | size + SHA-256 check, trial boot | HTTP download | inactive flash slot | `fw_state` on dashboard |
| F12 local alarm | node readings | same delay rules on the node | — | thresholds in flash | LED, buzzer, BOOT to silence |
| F14 threshold sync | web page or panel change | range check (−30 to 15 °C) | config report → `temp_max_req` → shared `temp_max` → `set_config` | shared attribute = source of truth | dashboard, panel, node page |

Member B adds the rows for F03–F08 and F13 (web page, gateway, panel, AI, dashboards, event page).

## 2.3. Feature Layers

### 2.3.1. Sensor Layer

**Requirements.** Temperature from −20 to +10 °C with about 0.5 °C accuracy, humidity for context, door state within a second, and an I2C bus shared with other peripherals.

| Option | Interface | Temperature range / accuracy | Notes |
| --- | --- | --- | --- |
| **SHT30 (chosen)** | I2C, 0x44 | −40 to 125 °C, ±0.2 °C typical [8] | Temperature and humidity in one part; CRC on every reading; same I2C port as Lab 3 |
| DHT20 | I2C, 0x38 | −40 to 80 °C, ±0.5 °C | Used in Lab 3, but less accurate and slower (80 ms conversion) |
| DS18B20 | 1-Wire | −55 to 125 °C, ±0.5 °C | Waterproof probe suits a freezer, but no humidity and a separate library |
| Modbus RS485 sensor (T02) | RS485 | industrial | No RS485 hardware available to the group |

**Choice.** SHT30 on GPIO 11/12 (the Lab 3 I2C port), with a magnetic reed switch for the door: it pulls the pin to GND when closed, and the internal pull-up is used.

The driver was rewritten as a non-blocking state machine. It triggers a single-shot measurement, returns, and collects the result 20 ms later, so the loop keeps serving ESP-NOW and the web page. Temperature and humidity are each checked with the sensor's CRC-8 (polynomial 0x31).

After three failed reads in a row, `sensor_ok` becomes false and the temperature is sent as `null`, so a broken sensor never raises a temperature alarm. The door uses an interrupt plus a 50 ms debounce, so an event leaves the node within about 60 ms.

**Limitation.** The SHT30 element is not sealed. Inside a freezer its humidity reading saturates and frost can damage it, so the boards sit outside the unit with only a short sensor cable inside (under 1 m, because I2C is sensitive to cable length).

### 2.3.2. Communication Layer

**Requirements.** Readings from inside a metal cabinet to a receiver a few metres away; commands back to the node; at least 95 % delivery at 10 m (NFR4); no unauthorised devices (NFR5).

| Option | Range / power | Infrastructure | Points | Decision |
| --- | --- | --- | --- | --- |
| **ESP-NOW (T06)** | Tens of metres, low latency, 250-byte frames [2] | None (peer-to-peer) | 1.5 | **Chosen** |
| BLE (T03) | Shorter, pairing and GATT design needed | None | 1.5 | Same points, more work |
| WiFi + MQTT per node | Needs the router at every unit | Router | — | Rejected: weak signal at the units |

**Packet design.** One packed 20-byte struct carries every uplink type: telemetry, door event, command ack and config report. It holds node id, message type, temperature and humidity ×10 as integers, door state, status bits (`sensor_ok`, `wifi_up`, `local_alarm`), sequence number, uptime, the threshold in use, and the firmware build. Downlink commands use a 12-byte struct. Both are defined once in `protocol.h` and checked at compile time with `static_assert`.

**Reliability.** ESP-NOW acknowledges each unicast frame at the MAC layer. The node waits for that result and retries up to 3 times with a short back-off. Commands are acknowledged a second time by the application (`ack` with the same `cmd_seq` and an `ok` flag, so a refused command is reported at once), and a repeated `cmd_seq` is acked again without being run twice.

**Security.** Frames are encrypted with a shared primary key (PMK) and a separate local key (LMK) for each node [2]. The keys are random 128-bit values. The receiver only adds the two node MACs as peers, ignores and reports any other sender, and drops frames addressed to another board. OTA uses HTTPS with the CoreIOT root certificate when it is configured.

**One radio, one channel.** The ESP32-S3 has one radio, so ESP-NOW, the node's access point and its station link must use the same channel. The router is locked to channel 6. Each node joins with a stored channel and BSSID instead of scanning, stops trying after 10 s, and keeps its own access point on channel 6. If the router turns out to be on another channel, the node drops the router link at once rather than lose ESP-NOW.

**Serial line and MQTT.** The receiver writes one JSON object per line, and the gateway publishes it with the ThingsBoard Gateway MQTT API (`v1/gateway/connect`, `…/telemetry`, `…/attributes`, `…/rpc`) [4]. Message formats are listed in `docs/message-format.md`.

### 2.3.3. IoT Gateway Layer

*(Member B: hardware platform, aggregation and command distribution T08, local panel T10, buffering, T15 question.)*

Two points come from the device side. First, a node is created under the gateway with device profile `cold-unit` (`"type":"cold-unit"` in `v1/gateway/connect`), because the rule chain and the OTA package are attached to that profile. Second, the gateway forwards commands as JSON lines and matches the node's `ack` by `cmd_seq`.

### 2.3.4. Artificial Intelligence Layer

*(Member B: T09 anomaly detection on the gateway.)* Its output (`anomaly_score`, `ai_event`) feeds the `AnomalyDetected` alarm in RuleChain (Section 2.3.5).

### 2.3.5. Application Layer and CoreIOT Platform

**Thresholds have one source of truth.** `temp_max`, `temp_delay_s` and `door_max_s` are shared attributes in CoreIOT. A change made on the node web page or the local panel is sent up as the client attribute `temp_max_req`. RuleChain checks the range and copies it into the shared attribute, and CoreIOT then pushes it to the gateway and the node. The node keeps a local change *pending* and repeats the report until that push arrives, so a lost frame cannot lose it. It never reports in answer to a push, so the cycle cannot loop.

**RuleChain (T12).** One rule chain, "Cold Unit", is the default chain of the `cold-unit` profile. It saves telemetry and attributes, and implements four smart features:

1. A temperature alarm with a delay window, so door openings and defrost cycles do not alert. The start of a breach is kept as a server attribute (`breach_since`).
2. A door-open alarm with its own window (`door_since`).
3. An anomaly alarm driven by the gateway's AI result.
4. An offline alarm from the gateway's 90 s liveness check (`node_online`), with CoreIOT's own inactivity event as a backup.

Readings that the gateway replays from its buffer after an outage are marked `backfill` and kept out of the alarm logic, so they are stored as history without raising late, false alarms.

It also runs the threshold sync above. Device-profile alarm rules could express items 1 and 2, but a rule chain was chosen because the sync and the AI and offline branches need it anyway, and every step can be shown in debug mode.

**Notifications (T13).** Each new or cleared alarm becomes one Telegram message through the REST API Call node and the Telegram Bot API `sendMessage` method [9]. Telegram was chosen over email because messages arrive in seconds on the phone and need no mail server. The text states the unit, the value, the limit, and how long the limit was exceeded, which is also the measurement for TC3 and TC4. The CoreIOT notification center (email) is the fallback.

**OTA (T14).** CoreIOT's OTA service stores the package, and assigning it sets the `fw_*` shared attributes on each device [6]. The gateway sees the new `fw_version` and sends `start_ota`.

The node then downloads the image over HTTP with its own device token [5], checks size and SHA-256, writes the inactive slot of a two-slot partition table, and restarts. The new image stays on trial until its first ESP-NOW frame is acknowledged. If that does not happen, the node falls back to the previous image: the bootloader's app rollback when available [3], otherwise a software fallback (120 s timeout or 3 unconfirmed boots). Progress is reported as `fw_state` telemetry (DOWNLOADING … UPDATED or FAILED).

*(Member B: device profile, template and dashboards T11, event page N06.)*

## 2.4. Feature – Technology Element Mapping

*Table 2.1. Mapping of features to technology elements*

| Feature | Short description | Technology codes | Device / Component |
| --- | --- | --- | --- |
| F01 | Temperature, humidity every 30 s; door on change | (sensor layer, no code) | Node: SHT30, reed switch |
| F02 | Encrypted radio link with retries | T06 | Node ↔ receiver |
| F03 | Node web page, threshold change with PIN | T07 | Node (web server: Member B) |
| F04 | Aggregation and publishing via Gateway API | T08 | PC gateway |
| F05 | Commands routed to nodes with acks | T08, T06 | Gateway → receiver → node |
| F06 | Local panel without internet | T10 | PC gateway |
| F07 | Anomaly detection per unit | T09 | PC gateway |
| F08 | Dashboards from one profile and template | T11 | CoreIOT |
| F09 | Delayed temperature and door alarms, AI and offline alarms | T12 | CoreIOT rule chain "Cold Unit" |
| F10 | Telegram notification on every alarm | T13 | CoreIOT REST API Call → Telegram |
| F11 | Firmware update over the air with rollback | T14 | CoreIOT OTA + node |
| F12 | Local LED/buzzer alarm without the gateway | (device feature) | Node |
| F13 | Event page with start, end, peak, CSV | N06 | PC gateway |
| F14 | One source of truth for thresholds | T12, T08, T06 | CoreIOT shared attributes, gateway, node |

Each claimed element serves at least one feature: T06 (F02, F05, F14), T07 (F03), T08 (F04, F05, F14), T09 (F07), T10 (F06), T11 (F08), T12 (F09, F14), T13 (F10), T14 (F11), N06 (F13). The planned total is 10.0 points, capped at 8 [1]. T15 is not claimed until the lecturer confirms what it requires.

## 2.5. New Technologies (if any)

**Telegram Bot API** [9] is the only technology used outside the T/N list. It is not graded on its own; it is the channel for T13.

A bot created with @BotFather receives a token. CoreIOT's REST API Call node posts `{"chat_id": …, "text": …}` to `https://api.telegram.org/bot<token>/sendMessage`, and the message appears in the staff group within seconds. The token and chat id are kept out of the public repository.

## 2.6. Hardware List

*Table 2.2. Hardware list*

| No. | Device / Component | Interface | Qty | Role in the system |
| --- | --- | --- | --- | --- |
| 1 | YoloUNO (ESP32-S3) | WiFi, ESP-NOW, USB | 2 | Sensor nodes `fridge-1`, `freezer-1` |
| 2 | YoloUNO (ESP32-S3) | ESP-NOW, USB CDC | 1 | Receiver (radio ↔ USB bridge) |
| 3 | SHT30 temperature/humidity sensor | I2C (0x44, GPIO 11/12) | 2 | Temperature and humidity in each unit |
| 4 | Magnetic reed switch + magnet | GPIO with pull-up | 2 | Door state |
| 5 | On-board LED (GPIO 48), optional active buzzer | GPIO | 2 | Local alarm (F12) |
| 6 | 5 V USB power adapter | USB | 2 | Node power (no battery in scope) |
| 7 | PC (or Raspberry Pi) | USB, Ethernet/WiFi | 1 | IoT gateway, local panel, AI |
| 8 | WiFi router locked to channel 6 | WiFi | 1 | Internet for the gateway; node web page and OTA |
