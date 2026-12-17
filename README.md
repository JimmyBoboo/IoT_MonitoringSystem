# Cold Storage Monitoring System

Course project for Internet of Things, HCMUT, semester 261 (2026–2027).

Two USB-powered ESP32-S3 nodes (YoloUNO) watch the temperature, humidity and door of a refrigerator and a freezer. They send readings over ESP-NOW to a receiver board on USB. A Python gateway on a PC publishes the readings to CoreIOT, routes commands back to the nodes, keeps working without internet, and runs an anomaly model per cold unit. CoreIOT stores the data, shows the dashboards and sends alarms to Telegram.

## Problem

Restaurants lose stock when a fridge fails or a door is left open, and the failure is often found only at the next manual check. Paper logs are easy to skip, and they give no history for slow faults, like a freezer that takes longer and longer to recover after the door closes. Metal walls also make WiFi unreliable next to cold units, so sensor traffic uses ESP-NOW instead of the router.

## Architecture

The system uses the IoT gateway model. Telemetry and commands only travel over ESP-NOW between the nodes and the receiver. The gateway is the only MQTT client that talks to CoreIOT. Each node also joins the router on a fixed WiFi channel, but only for its own web page (T07) and OTA download (T14, tried but TC8 failed). If the router is down, the node still has its own access point on the same channel.

```text
fridge-1 ──ESP-NOW──┐
                    ├── receiver ──USB JSON── gateway ──MQTT── CoreIOT ── dashboards, Telegram
freezer-1 ─ESP-NOW──┘                           │
                                                ├── local panel  (127.0.0.1:8080)
                                                ├── event page   (/events)
                                                └── AI model per unit

fridge-1  - - WiFi (web page and OTA only) - - CoreIOT
freezer-1 - - WiFi (web page and OTA only) - - CoreIOT
```

| node_id | CoreIOT device | Unit | Default temp_max |
| --- | --- | --- | --- |
| 1 | fridge-1 | Refrigerator | 5.0 °C |
| 2 | freezer-1 | Freezer | −15.0 °C |

CoreIOT shared attributes (`temp_max`, `temp_delay_s`, `door_max_s`) are the only source of truth for thresholds. A change made locally (node page or panel) goes up as `temp_max_req`, the RuleChain checks it, and the new value comes back down to the node. Demo delays are 15 s (temperature) and 20 s (door). The operating values in the report are 300 s and 120 s.

### Five layers

| Layer | What is there | Elements |
| --- | --- | --- |
| Sensor | SHT30 and a simulated door contact on each node, local LED alarm | FR1, FR12 |
| Communication | Encrypted ESP-NOW, USB serial, MQTT, WiFi for the node page and OTA | T06, T07 |
| Gateway | Serial reader, CoreIOT client, command router, SQLite buffer, liveness, local panel, event page | T08, T10, N06 |
| AI | Isolation Forest per cold unit on the gateway, z-score baseline | T09 |
| Cloud | CoreIOT device profile, dashboards, RuleChain, Telegram, OTA packages | T11, T12, T13 (T14 tried, TC8 failed) |

More detail: [docs/architecture.md](docs/architecture.md).

## Who did what

- **Member A (devices and alerts):** node and receiver firmware, SHT30 driver, ESP-NOW, WiFi channel lock, RuleChain and Telegram alerts, OTA.
- **Member B (gateway and interfaces):** node web page (`web_server.cpp`), all gateway modules, local panel, event page, AI model, CoreIOT dashboards.

## Quick start

Full step-by-step guide: [docs/setup.md](docs/setup.md). The short version:

1. **Firmware.** Copy `include/secrets.h.example` to `include/secrets.h` in `firmware/node` and `firmware/receiver` and fill in WiFi, channel, MACs, keys and tokens. Then:

   ```bash
   cd firmware/receiver && pio run -e receiver -t upload
   cd firmware/node     && pio run -e node -t upload     # once per node, with NODE_ID 1 and 2
   ```

2. **Gateway.**

   ```bash
   python3 -m venv .venv
   .venv/bin/pip install -r gateway/requirements.txt
   cp gateway/.env.example gateway/.env     # put the gateway device token in GATEWAY_TOKEN
   .venv/bin/python -m gateway.app --port /dev/cu.usbmodemXXXX
   ```

   No hardware? `python3 simulator/serial_sim.py | .venv/bin/python -m gateway.app --stdin`

3. **Open the pages.**
   - Local panel: http://127.0.0.1:8080
   - Event page: http://127.0.0.1:8080/events (CSV at `/events.csv`)
   - Node page: join the WiFi `ColdNode-1` (or `ColdNode-2`) and open http://192.168.4.1. Changing `temp_max` needs the PIN.
   - CoreIOT: import `coreiot/dashboard/cold_units_dashboard.json` and the rule chain in `coreiot/rulechain/`.

4. **AI model.** The trained models are in `gateway/models/` and load when the gateway starts. To train again, after the gateway has logged some hours of normal data (use `--since` so start-up and test data are left out):

   ```bash
   .venv/bin/python -m gateway.train_anomaly fridge-1 --since "2026-12-15 18:45"             # train and save the model
   .venv/bin/python -m gateway.train_anomaly fridge-1 --since "2026-12-15 18:45" --evaluate  # TC10: AI vs z-score
   ```

## Test results

Real hardware, 8–9 and 15–16 December 2026. Details in [docs/tests/member-b-tests.md](docs/tests/member-b-tests.md) and [docs/tests/member-a-tests.md](docs/tests/member-a-tests.md).

| Test | Result |
| --- | --- |
| TC1 normal telemetry | Pass. 100 % delivery in a continuous hour (fridge-1 377/377, freezer-1 453/453) |
| TC2 ESP-NOW range | Pass. 500/500 packets at 1, 5 and 10 m (through a wall) and inside the closed fridge, no retries |
| TC3 temperature alarm | Pass. Alarm and Telegram 19.3 s after the breach (delay 15 s) |
| TC4 door alarm (simulated door) | Pass. 20.5 s and 28.8 s (delay 20 s), cleared when closed |
| TC5 threshold from dashboard | Pass. Node page and panel show the new value in under 2 s |
| TC6 local control offline | Pass. Panel worked offline, 70 buffered readings uploaded after reconnect |
| TC7 node web page | Pass. Change from the phone reaches CoreIOT in under 1 s |
| TC8 OTA | Fail. The download completes, then the node crashes and keeps running build 1 |
| TC9 node offline | Pass. NodeOffline 90.5 s after the last reading |
| TC10 AI anomaly | Partly met. Fridge: AI 10/10 unplugged, 8/10 sensor warmed, 0/10 door ajar, same as the z-score baseline; freezer 0/10 for both; 0 false alarms (see the test file) |
| 24-hour run | 99.87 % (fridge-1) and 99.96 % (freezer-1) delivery to the gateway |

## Repository layout

```text
firmware/common/include/   protocol.h shared by node and receiver, mini_json.h
firmware/node/             sensor node (PlatformIO, Arduino, ESP32-S3), incl. web_server.cpp (T07)
firmware/receiver/         ESP-NOW receiver, bridges to USB serial
firmware/test_host/        host tests of the firmware logic with mocks
gateway/                   Python gateway (T08, T09, T10, N06), see gateway/README.md
coreiot/dashboard/         importable dashboard (T11)
coreiot/rulechain/         importable "Cold Unit" rule chain and its test
simulator/serial_sim.py    fake receiver lines for testing without boards
tools/                     CoreIOT test device, serial logger, TC2 loss analyser
docs/                      guides, message format, test results
```

## Documentation

| File | Content |
| --- | --- |
| [docs/setup.md](docs/setup.md) | Hardware, wiring, flashing, CoreIOT and gateway setup, how to use it |
| [docs/architecture.md](docs/architecture.md) | Data flow, gateway modules, commands, offline buffer, AI |
| [docs/message-format.md](docs/message-format.md) | ESP-NOW structs, serial JSON lines, MQTT topics |
| [gateway/README.md](gateway/README.md) | Gateway commands and troubleshooting |
| [docs/coreiot/](docs/coreiot/) | Dashboard, RuleChain and Telegram, OTA |
| [docs/tests/](docs/tests/) | Test plans and results for both members |

## Reused course material

- Lab 1: the paho-mqtt 2.x device pattern, used in the gateway client and `tools/coreiot_device_sim.py`.
- Lab 2: LED output and the YoloUNO board setup.
- Lab 3: I2C wiring on GPIO 11/12. The lab used a DHT20; the nodes use an SHT30, with our own driver (`firmware/node/src/sht30.cpp`) written from the Sensirion datasheet.
- Lab 4: the AP/STA idea (10 s timeout, AP fallback) in `wifi_link.cpp`, and the Arduino `WebServer` style in `web_server.cpp`.
- The CoreIOT dashboard started from the ThingsBoard demo thermostat dashboard and was changed for the cold units.

Everything else is written by the group.

## Not in the repository

CoreIOT tokens, WiFi passwords, ESP-NOW keys and MAC addresses live in `secrets.h` and `gateway/.env`, which are gitignored. Copy the `.example` files and fill them in on each machine. Logged data (`gateway/data/readings.db`) is not committed either.
