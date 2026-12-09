# Architecture

How the parts fit together and what each gateway module does. Field names and topics are in [message-format.md](message-format.md).

## Data flow

**Up (readings).** A node reads the SHT30 every 5 s and the reed switch all the time. It sends telemetry every 30 s, every 5 s while the temperature is over the limit or the door is open, and a door event at once when the door changes. The packet is a 20-byte encrypted ESP-NOW struct. The receiver checks the sender MAC, adds RSSI and prints one JSON line on USB serial. The gateway parses the line, logs it in SQLite, updates the panel and publishes it to CoreIOT as telemetry for the sub-device (`fridge-1` or `freezer-1`).

**Down (commands).** A threshold change on the CoreIOT dashboard updates a shared attribute. CoreIOT pushes it to the gateway, the command router turns it into a `set_config` JSON line, the receiver sends it over ESP-NOW, and the node answers with an ack. Dashboard buttons use RPC in the same way (`silence_alarm`, `ping`). A new OTA package (`fw_title` / `fw_version`) becomes `start_ota`.

**Local change.** The node web page and the local panel do not change the threshold on their own. The node keeps the request in flash and reports it (`config_report`). The gateway publishes it as the client attribute `temp_max_req`. The RuleChain checks the range (−30 to 15 °C), saves it as the shared `temp_max`, and that comes back down to the node. So CoreIOT stays the only source of truth.

## Node firmware (`firmware/node`)

| File | Job |
| --- | --- |
| `sensor.cpp`, `sht30.cpp` | SHT30 reading with CRC check, door polling with debounce |
| `node_app.cpp` | Telemetry timing, local alarm rules, commands and acks, thresholds in flash |
| `espnow_link.cpp` | Encrypted ESP-NOW to the receiver, up to 3 retries |
| `wifi_link.cpp` | AP+STA on a fixed channel, own access point `ColdNode-<id>` |
| `web_server.cpp` | Node web page (T07, Member B) |
| `local_alarm.cpp` | LED (and optional buzzer) alarm, works without the gateway |
| `ota_update.cpp`, `coreiot_http.cpp` | OTA download from CoreIOT with rollback (T14) |

The receiver (`firmware/receiver`) makes no decisions. It only allow-lists the two node MACs and bridges ESP-NOW to USB serial both ways.

### Node web page (T07)

`web_server.cpp` uses the Arduino `WebServer` on port 80, like in Lab 4. It is reachable on the node's own access point (`http://192.168.4.1`) and on the router address when the node is joined.

- `GET /` shows temperature, humidity, door, alarm and threshold, and polls `/api/status` every 2 s.
- `POST /api/temp_max` asks for a new `temp_max`. It needs the PIN (`WEB_PIN` in `secrets.h`). After 5 wrong PINs the form is locked for 60 s.
- `POST /api/silence` silences the local alarm.

The page only calls `node_api.h` (Member A's code), so it does not touch the sensor or ESP-NOW directly.

## Gateway (`gateway/`)

One Python process, `gateway/app.py`. The main loop reads serial lines and calls the modules. MQTT runs on the paho thread, and the panel runs Flask on its own thread.

| Module | Element | What it does |
| --- | --- | --- |
| `serial_reader.py` | T08 | Parses receiver lines: telemetry, door_event, ack, config_report, cmd_status. Maps `node_id` to the device name from `nodes.yaml` |
| `coreiot_client.py` | T08 | One MQTT connection with the gateway token. ThingsBoard Gateway API (`v1/gateway/connect`, `telemetry`, `attributes`, `rpc`, `attributes/request`). Reconnects by itself |
| `command_router.py` | T08, FR5 | Queue per node, one command in flight. Waits 2 s for the ack with the same `cmd_seq`, retries once, then reports failure. RPC replies go back to CoreIOT |
| `buffer.py` | T08, NFR2 | SQLite log of every reading (training data for T09) and the upload queue used while CoreIOT is down |
| `liveness.py` | T08 | Marks a node offline after 90 s (3 missed readings). The gateway sends `node_online: false` and disconnects the sub-device |
| `panel.py` | T10 | Local page: latest values, 3-hour graph, `temp_max` form, silence button, last commands |
| `events.py` | N06 | Event page: own detection of temp_high, door_open, sensor_fault, offline and AI events, with start, end, peak and CSV export |
| `anomaly.py`, `train_anomaly.py` | T09 | Isolation Forest per unit, z-score baseline, training and the TC10 evaluation |

### Offline buffer

When the MQTT link drops, publish fails and the reading goes into the `upload_queue` table with its original timestamp. The panel and commands to the nodes keep working, because they only need the serial port. When the link comes back, the gateway connects the sub-devices again and replays the queue oldest first, 100 readings per loop, with `backfill: true`. The RuleChain ignores backfill readings, so old data never raises a new alarm. The queue survives a gateway restart.

### Local panel (T10)

Flask on `127.0.0.1:8080` (use `--panel-host 0.0.0.0` for the LAN). It reads from memory and the serial line, not from CoreIOT, so it works with the internet off. A `temp_max` change from the panel goes to the node at once and is sent to CoreIOT as `temp_max_req`. If CoreIOT is offline, the request waits and is sent when the link is back.

### Event page (N06)

`/events` on the same Flask app, separate from the panel. Events are opened by the gateway's own rules (with the same delays as the node and the RuleChain, synced from the shared attributes) and closed when the condition clears. Each event has unit, type, start, end and peak value. `/events.csv` exports the list.

### AI model (T09)

Every 10 minutes the gateway takes the last 10-minute window for each unit and computes six features:

- mean and slope of the temperature
- recovery time after the door closes
- number of door openings and total open time
- deviation from the average for the same hour

An Isolation Forest per unit (scikit-learn) gives a score that is turned into `anomaly_score` from 0 to 1. Above 0.5 the window is an anomaly, and `ai_event` is `unusual_door_pattern` or `slow_recovery`, depending on whether the door features or the temperature features are furthest from normal. Otherwise `ai_event` is `none`. Both values go to CoreIOT, where the RuleChain raises `AnomalyDetected`. A simple z-score rule on the same features is the baseline that the model is compared with in TC10.

The model is trained on the group's own logged data. `train_anomaly.py <device>` trains on everything in `readings.db` and saves `gateway/models/<device>.joblib`. With `--evaluate` it trains on the first 70 %, injects faults (unplugged, door ajar, sensor warmed) into the rest, and prints detection rate and false alarms per day for the AI and the z-score baseline.

## CoreIOT

- Gateway device `cold-gateaway` with "Is gateway" on. Its token is the only one the gateway uses.
- Sub-devices `fridge-1` and `freezer-1` on profile `cold-unit`. The gateway creates them on first connect.
- Rule chain "Cold Unit" on the profile: HighTemperature, DoorOpen, NodeOffline, AnomalyDetected, threshold sync and Telegram messages. See [coreiot/rulechain-and-alerts.md](coreiot/rulechain-and-alerts.md).
- Dashboard "Cold units": table of all units plus alarm table, and one unit view with graphs and a threshold form, shared by both units. See [coreiot/dashboard-guide.md](coreiot/dashboard-guide.md).
