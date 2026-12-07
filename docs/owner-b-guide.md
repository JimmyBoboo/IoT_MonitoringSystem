# Owner B guide: gateway, panel, and CoreIOT

Group note for the gateway on this branch (7 December 2026). Field names, device names, and MQTT topics are fixed in `docs/message-format.md`. Do not invent a second mapping.

Owner B owns the gateway and the screens that sit on it.

| Item | What this build does |
| --- | --- |
| T08 | Read receiver lines, publish them with the gateway token, mark a silent node offline, keep a local log |
| T10 | Local page with the latest value for each unit |
| T11 | Device profile `cold-unit` and the first dashboard, created in the CoreIOT UI |

Not in this build: the command router, re-upload after MQTT comes back, threshold buttons, the node web page (T07), anomaly detection (T09), and the event page (N06). Section 7 says what is still open so those steps are not guessed.

## 0. Check on a computer (no board)

Run every command from the repository root, the folder that contains `gateway/` and `simulator/`. The shell does not search the current folder, so `probe_coreiot.py` by itself is `command not found`, including when you are already inside `gateway/`. The script is a module because it imports `gateway.coreiot_client`:

```bash
python3 -m venv .venv
.venv/bin/pip install -r gateway/requirements.txt
.venv/bin/python -m gateway.probe_coreiot
```

Without `GATEWAY_TOKEN` the probe stops and tells you to set it. That is the expected result before section 1. The packages (`paho-mqtt`, `python-dotenv`, `pyyaml`, Flask) are in `.venv`. The system `python3` does not have them.

A full local path, still with no token and no board:

```bash
.venv/bin/python simulator/serial_sim.py | .venv/bin/python -m gateway.app --stdin
```

The terminal prints `local fridge-1` and `local freezer-1`. The panel is at `http://127.0.0.1:8080`. Stop it with Ctrl+C.

## 1. CoreIOT: gateway device, profile, dashboard (T11)

Do this in the browser at `app.coreiot.io` before expecting dots on a dashboard.

1. Create a **Gateway** device. This token is not a node token. Member A keeps `fridge-1` and `freezer-1` tokens in `secrets.h`.
2. Copy `gateway/.env.example` to `gateway/.env`. Set `GATEWAY_TOKEN` to the gateway access token. `.env` is gitignored. Leave the host as `app.coreiot.io` and the port as `1883`. The token is the MQTT username. The password is empty.
3. Create device profile `cold-unit`.
   - Telemetry: `temperature`, `humidity`, `door_open`, `sensor_ok`, `rssi`, `seq`.
   - Shared attributes (the threshold source of truth): `temp_max`, `temp_delay_s`, `door_max_s`.
   - Client attributes: `temp_max_req`, `fw_build`, `fw_state`.
4. Make one dashboard template with temperature, humidity, and door, and one dashboard that uses it for `fridge-1` and `freezer-1`.

The gateway creates the sub-devices when it publishes connect with `"type":"cold-unit"`. You do not have to create `fridge-1` by hand for that path. Names come from `gateway/nodes.yaml`: node 1 is `fridge-1` (5.0 °C), node 2 is `freezer-1` (−15.0 °C).

## 2. Confirm the topics

From the repository root, with the token in `gateway/.env`:

```bash
.venv/bin/python -m gateway.probe_coreiot
```

A good run prints `CONNACK 0`, then `published v1/gateway/connect fridge-1` and `published v1/gateway/telemetry fridge-1`. In CoreIOT, `fridge-1` shows a temperature of 4.2. The same connection subscribes to `v1/gateway/attributes` and `v1/gateway/rpc` and prints anything that arrives. The probe does not answer those messages.

The client uses paho-mqtt 2.x and the ThingsBoard Gateway MQTT API shapes:

- connect: `{"device":"fridge-1","type":"cold-unit"}`
- telemetry: `{"fridge-1":[{"ts": <ms>, "values": {"temperature": 4.2, ...}}]}`
- client attributes, used later by the running gateway for `fw_build`: `{"fridge-1":{"fw_build": 3}}`
- disconnect: `{"device":"fridge-1"}`

If the broker rejects the topic or the payload, fix `gateway/coreiot_client.py` before trusting the dashboard.

## 3. Simulator, panel, and dashboard

```bash
.venv/bin/python simulator/serial_sim.py | .venv/bin/python -m gateway.app --stdin
```

The simulator writes one JSON line per node every 30 seconds and keeps going. On every fourth sample both doors are open. The other samples have the door closed. Two fault modes replace that cycle:

```bash
.venv/bin/python simulator/serial_sim.py --fault warm
.venv/bin/python simulator/serial_sim.py --fault door
```

`--fault warm` holds the temperature 2 °C above `temp_max` (7.0 °C and −13.0 °C). `--fault door` holds both doors open. `--interval` changes the pause. The default is 30.

With a valid token the log shows `v1/gateway/connect` the first time a device is seen, then `v1/gateway/telemetry` with `temperature`. The same values appear on the CoreIOT dashboard and on `http://127.0.0.1:8080` (device, unit, temperature, humidity, door, sensor, last seen). The page refreshes every 5 seconds and does not open its own MQTT connection.

Port 8080 is the default because macOS AirPlay already listens on 5000, so a panel on 5000 does not reliably get the browser. `--panel-port` selects another port.

Every accepted line is appended to `gateway/data/readings.db` (table `readings`, original timestamp in `ts_ms`). The file is gitignored. Leave the gateway running when you want the 24-hour log for later training.

Stop the simulator and leave the gateway up. After 90 seconds without a line the log prints `v1/gateway/disconnect fridge-1` and the same for `freezer-1`, once each. The next reading connects that device again.

A bad line is skipped. An unknown `node_id` prints `skip: unknown node_id …` and the process keeps running.

## 4. What the running gateway does

`gateway/app.py` is the process. It loads `gateway/.env` and `gateway/nodes.yaml`, opens the database, starts the panel, then connects to CoreIOT when the token is set. If the token is missing or the broker is down, it still logs and serves the panel.

| Module | Role in this build |
| --- | --- |
| `gateway/serial_reader.py` | `load_nodes()` reads `nodes.yaml`. `parse_line()` checks the telemetry fields and attaches `device_name`. |
| `gateway/coreiot_client.py` | One MQTT session. Publishes connect, telemetry (keeps `ts` when set), `fw_build`, and disconnect. Subscribes to attributes and RPC. |
| `gateway/liveness.py` | After 90 seconds of silence, that node is listed once. A new reading clears the mark. |
| `gateway/buffer.py` | `log_reading()` stores every reading. `enqueue_reading()` and `pending_readings()` are still the later offline queue. |
| `gateway/panel.py` | Latest row per device, from memory. `create_app()` does not connect to CoreIOT. |

Telemetry published for a line is `temperature`, `humidity`, `door_open`, `sensor_ok`, `rssi`, and `seq`. `fw_build` goes out as a client attribute. An ordinary telemetry line does not publish `temp_max_req`. That key is for a local change request, which this build does not send.

Shared-attribute updates and RPC are printed and stored as the last payload. Nothing is turned into a serial command yet.

## 5. The real receiver

When Member A’s receiver is on USB, use the serial port instead of the simulator. Baud is 115200 (`SERIAL_BAUD` in `.env`).

```bash
.venv/bin/python -m gateway.app --port /dev/cu.usbserial-XXXX
```

On Linux the port is often `/dev/ttyUSB0`. `--stdin` and `--port` together are rejected. The JSON on the wire is the same shape the simulator prints, one object per line.

## 6. Working with Owner A

- Connect a node as `{"device":"fridge-1","type":"cold-unit"}` (and the same for `freezer-1`). Send connect again after a disconnect, when the next reading arrives.
- Keep his telemetry keys. The dashboard and his RuleChain read those names.
- Publish `v1/gateway/disconnect` after 90 seconds without data, once. He uses that for the inactivity alarm.
- Publish `fw_build` from the serial line. Do not publish `temp_max` as `temp_max_req` unless the line is a real local change (`config_report` with a local request). That path is not built yet.
- Attribute and RPC traffic is visible in the gateway log. Acting on `set_config`, `silence_alarm`, and `start_ota` waits for the command router.
- Commit with your own GitHub account and open a pull request so he can review the gateway.

## 7. Not in this build

These are named in the task list and in the source files, and they still raise `NotImplementedError` or are only a skeleton. This guide does not describe how to demo them.

- `gateway/command_router.py`: `cmd_seq`, one retry, then report failure. Routing `set_config`, `silence_alarm`, and `start_ota` onto the serial port.
- Offline queue: store while MQTT is down, upload later with the original timestamp.
- Panel history, threshold edits, and an alarm-silence button that works with no internet.
- Node web page in `firmware/node/src/web_server.cpp` (T07).
- Anomaly score and `ai_event` (T09), and the separate event page (N06).
