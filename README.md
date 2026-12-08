# Cold Storage Monitoring System

A course project for Internet of Things, HCMUT, Semester 261 (2026–2027). Two USB-powered ESP32-S3 nodes (YoloUNO) watch the temperature, humidity, and door of a refrigerator and a freezer. They send readings over ESP-NOW to a receiver board. A Python gateway on a PC publishes those readings to CoreIOT, runs anomaly detection, and sends commands back to the nodes.

**Status (6 December 2026).** Member A's part is implemented and host-tested: node and receiver firmware (FR1, FR12, T06, WiFi channel lock, T14) and the CoreIOT rule chain with Telegram alerts (T12, T13). It still needs testing on the boards and on CoreIOT (`docs/tests/member-a-tests.md`). Member B's part (gateway, node web page, dashboards, AI, event page) is still a skeleton.

Staff should be alerted within one minute after a temperature or door problem passes its delay window. Every claimed technology element has to be shown in a demo video. Target delivery is 10 December 2026, before 11 December.

## Problem

Restaurants lose stock when a fridge fails or a door is left open, and the failure is often found only at the next manual check. Paper logs are easy to skip. There is no history for slow faults, such as a freezer that takes longer and longer to recover after the door closes. Metal walls also make WiFi unreliable next to cold units, so sensor traffic uses ESP-NOW instead of the router.

## Architecture

The system uses the IoT Gateway model. Telemetry and commands travel only over ESP-NOW between the nodes and the receiver. The gateway is the only MQTT client that talks to CoreIOT. Each node also joins the router on a fixed channel, and only for two side jobs: its own web page (T07) and OTA firmware download (T14). If the router is down, the node opens its own access point on the same channel.

```text
fridge-1 ──ESP-NOW──┐
                    ├── receiver ──USB JSON── gateway ──MQTT── CoreIOT
freezer-1 ─ESP-NOW──┘                              │
                                                   └── local panel, event page, anomaly model

fridge-1  - - WiFi (web page and OTA only) - - CoreIOT
freezer-1 - - WiFi (web page and OTA only) - - CoreIOT
```

Solid paths carry telemetry and commands. Dashed paths are WiFi side jobs.

| node_id | CoreIOT device name | Unit | Default temp_max |
| --- | --- | --- | --- |
| 1 | fridge-1 | Refrigerator | 5.0 °C |
| 2 | freezer-1 | Freezer | −15.0 °C |

Demo delays are `temp_delay_s` = 15 and `door_max_s` = 20. Operating values for the report are 300 and 120. CoreIOT shared attributes are the only source of truth for thresholds. A local change is sent up as the client attribute `temp_max_req` and comes back down after RuleChain accepts it.

Nodes stay powered from USB or a 5 V adapter. They do not sleep. There is no `battery_pct` field.

## Five layers

| Layer | What lives there | Elements |
| --- | --- | --- |
| Sensor | SHT30 and reed switch on each node, local LED or buzzer | FR1, FR12 |
| Communication | ESP-NOW, USB serial, MQTT, WiFi for the web page and OTA | T06, T07 |
| Gateway | Serial reader, Gateway API client, command router, SQLite buffer, local panel, event page | T08, T10, N06 |
| AI | Anomaly detection per cold unit on the gateway | T09 |
| Cloud | CoreIOT device profile, dashboards, RuleChain, notifications, OTA packages | T11, T12, T13, T14 |

Planned technology total is 10.0, capped at 8. T15 is not claimed. If OTA (T14, 2.0 points) fails, the technology score can still reach 8.0.

Member A owns devices and alerts: sensor firmware, ESP-NOW, the receiver, the WiFi channel lock, RuleChain, notifications, and OTA. Member B owns gateway and interfaces: `web_server.cpp` (it may only call Member A's WiFi init), the gateway modules, the device profile and dashboards, and the event page.

## Hardware assumptions

- 3 YoloUNO boards: 2 nodes and 1 receiver.
- One SHT30 (I2C address `0x44`, ADDR pin to GND) and one magnetic reed switch per node. I2C uses GPIO 11 (SDA) and GPIO 12 (SCL), the same port as in Lab 3. Keep the I2C cable under 1 m. Mount the board outside the cold unit and run only the sensor cable inside.
- The test router can be locked to one WiFi channel. The gateway PC can reach `app.coreiot.io` on port 1883.

Out of scope: compressor control, battery power, RS485/Modbus, certified food-safety accuracy, a mobile app, and multi-restaurant support.

## Repository layout

```text
docs/message-format.md        Frozen section 6 contract + Member A extensions (serial lines, rules)
docs/coreiot/                 RuleChain + Telegram alerts setup (T12, T13), OTA guide (T14)
docs/tests/member-a-tests.md  Bring-up order, TC2, TC3, TC4, TC8, TC9, 24-hour run
docs/report/                  Report drafts (Member A: chapters 2 and 5, own parts of 3-4)
docs/demo/shot-list.md        One clip per graded element for the demo video
firmware/common/include/      protocol.h (one shared copy) and mini_json.h
firmware/node/                Sensor node (PlatformIO, Arduino, ESP32-S3)
firmware/receiver/            ESP-NOW receiver, USB serial, no decisions of its own
firmware/test_host/           Host tests of the firmware logic with Arduino/ESP-IDF mocks
coreiot/rulechain/            Importable "Cold Unit" rule chain, its scripts and offline test
gateway/                      Python gateway modules (Member B)
simulator/serial_sim.py       Prints a few example serial lines
tools/                        CoreIOT test device, receiver logger, TC2 loss analyser
```

The packed structs live in `firmware/common/include/protocol.h`. Both firmware projects include it (`-I ../common/include`), so the node and the receiver cannot drift apart. It must stay identical to `docs/message-format.md`.

## What is implemented

**Member A (devices and alerts)**
- Node firmware: non-blocking SHT30 driver with CRC check; reed switch with interrupt and 50 ms debounce; telemetry every 30 s (every 5 s while over the limit or the door is open); door events at once; local LED/buzzer alarm with the same delay rules as CoreIOT; thresholds in flash; command handling with acks (`ok:false` for refused commands) and duplicate protection; local threshold changes kept pending in flash and re-reported until CoreIOT confirms them; BOOT button and a serial console (`help`).
- Encrypted ESP-NOW with random 128-bit hex keys (one PMK, one LMK per node) and up to 3 retries; both ends check sender and destination MACs; the receiver allow-lists the node MACs, adds RSSI, and bridges to USB serial in both directions.
- WiFi in AP+STA locked to `WIFI_CHANNEL`, connecting without scanning, AP-only fallback after 10 s, and a guard against a router on the wrong channel.
- OTA from CoreIOT over HTTP, or HTTPS with certificate check, with the node's own token; SHA-256/MD5 check; no downgrade; `fw_state` reporting; confirmation on the first ESP-NOW delivery; rollback (bootloader or software fallback).
- `node_api.h` for Member B's web page: `node_snapshot()`, `node_request_temp_max()`, `node_request_silence()`.
- Rule chain "Cold Unit": `HighTemperature`, `DoorOpen`, `AnomalyDetected`, `NodeOffline` (gateway `node_online` + CoreIOT inactivity), threshold sync, Telegram notifications; replayed `backfill` readings never raise alarms.
- Tools for TC2 and the 24-hour log, a Lab 1 style CoreIOT test device, the test plan, report drafts, and a Vietnamese step-by-step guide (`docs/HUONG_DAN_OWNER_A.md`).

**Member B (gateway and interfaces)**: still the skeleton. Gateway modules raise `NotImplementedError`; `gateway/app.py` imports them and exits. `web_server.cpp` is a stub and can now use `node_api.h`.

```bash
python simulator/serial_sim.py      # example serial lines
python -m gateway.app               # exits with a notice until Member B's runtime exists
```

## What is still missing

Dates are the build calendar. Items marked **(A: code done)** are implemented and host-tested but not yet run on the boards or on CoreIOT.

**3 December.** One node publishes straight to CoreIOT (Lab 1 style), with the first RuleChain alarm and notification (A: code done; `tools/coreiot_device_sim.py` plays the Lab 1 device). Device profile `cold-unit`, one dashboard template, and a first dashboard. Gateway reads serial lines (real or simulated) and publishes telemetry. Gateway API topics checked against CoreIOT. T15 question sent to the lecturer.

**4–5 December.** Encrypted ESP-NOW between both nodes and the receiver, MAC allow-list, up to 3 retries (A: code done). Gateway connected to CoreIOT with telemetry and attribute updates, and a local-panel skeleton. Fixed-channel WiFi (`WiFi.begin(ssid, pass, channel, bssid)`) and access-point fallback on the same channel (A: code done). First OTA test on one node: download with the node's own token, write the inactive partition, confirm after the first successful ESP-NOW send, otherwise roll back (A: code done). End to end path: node, receiver, gateway, dashboard. Start a 24-hour log on the evening of 4 December so training data exists on 8 December.

**6–7 December.** RuleChain threshold sync (`temp_max_req` from −30 to 15 °C saved as shared `temp_max`) and the `DoorOpen` alarm (A: code done). Gateway relays `start_ota`. Node web page with a PIN and a config report (`msg_type` 3). Command router that waits for the matching `cmd_seq` and retries once. SQLite buffer that keeps original timestamps. Local panel that still works with no internet. The same threshold shown on the node, the panel, and CoreIOT.

**8–9 December.** Isolation Forest per unit (T09) on 10-minute windows: mean, slope, recovery time after the door closes, number and length of door openings, and deviation from the same hour's average. Output `anomaly_score` (0–1) and `ai_event` (`slow_recovery` or `unusual_door_pattern`), compared with a z-score baseline. Separate event page (N06) with start, end, unit, type, peak, and CSV export. Test cases TC1–TC10 and a 5–10 minute demo video with one clip per element T06–T14 and N06.

**10 December.** Report chapters 1–6, README finished as a user guide, 50/50 task table, and the LMS hand-in (report, code, video link).

Also not in this repository: CoreIOT tokens, WiFi credentials, board MAC addresses, real measurements, screenshots, and the demo video. Copy `secrets.h.example` to `secrets.h` and `.env.example` to `.env` on each machine. Those copies are gitignored.

## Reused course material

The report must say what was reused:

- Lab 3: I2C wiring on GPIO 11/12 and the read-temperature/read-humidity flow. The lab used a DHT20; the nodes use an SHT30 (address 0x44). The driver in `firmware/node/src/sht30.cpp` is written by the group from the Sensirion datasheet (non-blocking single shot, with CRC).
- Lab 4: the AP/STA state machine idea (10 s timeout, AP fallback) in `wifi_link.cpp`; the web server itself is Member B's.
- Lab 1: the paho-mqtt 2.x device pattern in `tools/coreiot_device_sim.py` (and Member B's gateway).
- Lab 2: on-board LED on GPIO 48 and the `yolo_uno` board setup.

Everything else is written by the group.

## Firmware toolchain

Arduino framework via PlatformIO. Each firmware folder is its own project. Copy `include/secrets.h.example` to `include/secrets.h` in each folder first (gitignored).

```bash
cd firmware/receiver && pio run -e receiver -t upload
cd firmware/node     && pio run -e node -t upload && pio device monitor   # type "help"
```

The toolchain is pinned to pioarduino 54.03.21-2 (Arduino-ESP32 3.2.x, ESP-IDF 5.4), so both members build with the same versions. Environments: `node` / `receiver` use the generic `esp32-s3-devkitc-1` definition with the 8 MB layout (`default_8MB.csv`, two OTA slots), and build out of the box. `node_yolo` / `receiver_yolo` use the course board (`board = yolo_uno`): copy `boards/yolo_uno.json` from the Lab 2/3 template into the project first. Both set `ARDUINO_USB_CDC_ON_BOOT=1`, so `Serial` uses the YoloUNO USB-C port, as in the labs. `node_ota_v2` and `node_ota_rollback` build the OTA test images (see `docs/coreiot/ota-guide.md`).

Host tests (no board needed): `firmware/test_host/run_tests.sh`. Rule chain test: `cd coreiot/rulechain && node test_rulechain.js`.

Python dependencies for the gateway work are listed in `gateway/requirements.txt`. The tools need `paho-mqtt>=2.0` and `pyserial`.
