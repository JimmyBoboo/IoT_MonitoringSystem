# Cold Storage Monitoring System

A course project for Internet of Things, HCMUT, Semester 261 (2026–2027). Two USB-powered ESP32-S3 nodes (YoloUNO) watch the temperature, humidity, and door of a refrigerator and a freezer. They send readings over ESP-NOW to a receiver board. A Python gateway on a PC publishes those readings to CoreIOT, runs anomaly detection, and sends commands back to the nodes.

This repository is a **skeleton**. The folders, module names, and message format from Tech Spec v2 are in place. The behaviour is not built yet. Nothing here connects to CoreIOT, drives a sensor, or trains a model.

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
| Sensor | DHT20 and reed switch on each node, local LED or buzzer | FR1, FR12 |
| Communication | ESP-NOW, USB serial, MQTT, WiFi for the web page and OTA | T06, T07 |
| Gateway | Serial reader, Gateway API client, command router, SQLite buffer, local panel, event page | T08, T10, N06 |
| AI | Anomaly detection per cold unit on the gateway | T09 |
| Cloud | CoreIOT device profile, dashboards, RuleChain, notifications, OTA packages | T11, T12, T13, T14 |

Planned technology total is 10.0, capped at 8. T15 is not claimed. If OTA (T14, 2.0 points) fails, the technology score can still reach 8.0.

Member A owns devices and alerts: sensor firmware, ESP-NOW, the receiver, the WiFi channel lock, RuleChain, notifications, and OTA. Member B owns gateway and interfaces: `web_server.cpp` (it may only call Member A's WiFi init), the gateway modules, the device profile and dashboards, and the event page.

## Hardware assumptions

- 3 YoloUNO boards: 2 nodes and 1 receiver.
- One DHT20 (I2C address `0x38`) and one magnetic reed switch per node. I2C uses GPIO 11 (SDA) and GPIO 12 (SCL), as in Lab 3. Keep the I2C cable under 1 m. Mount the board outside the cold unit and run only the sensor cable inside.
- The test router can be locked to one WiFi channel. The gateway PC can reach `app.coreiot.io` on port 1883.

Out of scope: compressor control, battery power, RS485/Modbus, certified food-safety accuracy, a mobile app, and multi-restaurant support.

## Repository layout

```text
docs/message-format.md     Frozen section 6 contract
firmware/node/             Sensor node (PlatformIO, Arduino, ESP32-S3)
firmware/receiver/         ESP-NOW receiver, USB serial, no decisions of its own
gateway/                   Python gateway modules (not wired to a broker yet)
simulator/serial_sim.py    Prints a few example serial lines
```

The packed structs live in `firmware/node/include/protocol.h` and `firmware/receiver/include/protocol.h`. They must stay identical to `docs/message-format.md`.

## What this skeleton contains

- The message format: `node_msg_t` (20 bytes), `node_cmd_t` (12 bytes), the JSON lines, the CoreIOT keys, and the Gateway API topic names.
- PlatformIO projects for the node and the receiver. Each source file names the requirement it will implement. Function bodies are empty.
- Gateway modules with the names from spec section 7.3–7.5. Calling them raises `NotImplementedError`. `gateway/app.py` imports them and exits.
- `gateway/nodes.yaml` with `fridge-1` and `freezer-1`.
- Example files for secrets: `firmware/node/include/secrets.h.example` and `gateway/.env.example`.
- A simulator that prints three example telemetry lines and stops. It does not simulate faults, buffering, or CoreIOT.

See the format in action:

```bash
python simulator/serial_sim.py
```

The gateway is not runnable beyond the exit notice:

```bash
python -m gateway.app
```

## What is still missing

Dates are the build calendar. None of the items below are done.

**3 December.** One node publishes straight to CoreIOT (Lab 1 style), with the first RuleChain alarm and notification. Device profile `cold-unit`, one dashboard template, and a first dashboard. Gateway reads serial lines (real or simulated) and publishes telemetry. Gateway API topics checked against CoreIOT. T15 question sent to the lecturer.

**4–5 December.** Encrypted ESP-NOW between both nodes and the receiver, MAC allow-list, up to 3 retries. Gateway connected to CoreIOT with telemetry and attribute updates, and a local-panel skeleton. Fixed-channel WiFi (`WiFi.begin(ssid, pass, channel, bssid)`) and access-point fallback on the same channel. First OTA test on one node: download with the node's own token, write the inactive partition, confirm after the first successful ESP-NOW send, otherwise roll back. End to end path: node, receiver, gateway, dashboard. Start a 24-hour log on the evening of 4 December so training data exists on 8 December.

**6–7 December.** RuleChain threshold sync (`temp_max_req` from −30 to 15 °C saved as shared `temp_max`) and the `DoorOpen` alarm. Gateway relays `start_ota`. Node web page with a PIN and a config report (`msg_type` 3). Command router that waits for the matching `cmd_seq` and retries once. SQLite buffer that keeps original timestamps. Local panel that still works with no internet. The same threshold shown on the node, the panel, and CoreIOT.

**8–9 December.** Isolation Forest per unit (T09) on 10-minute windows: mean, slope, recovery time after the door closes, number and length of door openings, and deviation from the same hour's average. Output `anomaly_score` (0–1) and `ai_event` (`slow_recovery` or `unusual_door_pattern`), compared with a z-score baseline. Separate event page (N06) with start, end, unit, type, peak, and CSV export. Test cases TC1–TC10 and a 5–10 minute demo video with one clip per element T06–T14 and N06.

**10 December.** Report chapters 1–6, README finished as a user guide, 50/50 task table, and the LMS hand-in (report, code, video link).

Also not in this repository: CoreIOT tokens, WiFi credentials, board MAC addresses, real measurements, screenshots, and the demo video. Copy `secrets.h.example` to `secrets.h` and `.env.example` to `.env` on each machine. Those copies are gitignored.

## Reused course material

The report must say what was reused. Planned reuse, not copied into this skeleton yet:

- DHT20 driver and project layout from Lab 3.
- AP/STA web server and state machine from Lab 4.
- paho-mqtt client pattern from Lab 1.

Everything else is written by the group.

## Firmware toolchain

Arduino framework via PlatformIO. Each firmware folder is its own project:

```bash
cd firmware/node
pio run

cd firmware/receiver
pio run
```

`board = esp32-s3-devkitc-1` is a placeholder. Change it if the YoloUNO board definition differs. Python dependencies for the later gateway work are listed in `gateway/requirements.txt` and are not required to print the sample serial lines.
