# Gateway (Member B)

Python gateway that sits between the receiver board and CoreIOT. It reads the
receiver's JSON lines, publishes them through the CoreIOT Gateway API, routes
commands back to the nodes, buffers data while offline, runs the anomaly model
and serves the local panel and the event page.

| Module | What it does | Element |
| --- | --- | --- |
| `serial_reader.py` | parses receiver lines (telemetry, door_event, ack, config_report, cmd_status) | T08 |
| `coreiot_client.py` | one MQTT connection with the gateway token, connect/telemetry/attributes/RPC | T08 |
| `command_router.py` | set_config, silence_alarm, start_ota, ping; waits 2 s for the ack and retries once | T08 |
| `buffer.py` | SQLite log of all readings and the upload queue used while CoreIOT is down | T08 |
| `liveness.py` | marks a node offline after 90 s without data | T08 |
| `panel.py` | local web panel: values, 3 h graph, threshold, silence button | T10 |
| `events.py` | event page with start, end and peak, CSV export | N06 |
| `anomaly.py`, `train_anomaly.py` | Isolation Forest per unit and the TC10 evaluation | T09 |

The message format is in `docs/message-format.md`.

## Setup

```bash
cd IoT_MonitoringSystem
python3 -m venv .venv
.venv/bin/pip install -r gateway/requirements.txt
cp gateway/.env.example gateway/.env
```

Put the access token of the **gateway device** in `gateway/.env` (`GATEWAY_TOKEN=...`).
In CoreIOT the gateway device must have "Is gateway" turned on. Without a token the
gateway still runs, but only logs locally and serves the panel.

Check the connection once:

```bash
.venv/bin/python -m gateway.probe_coreiot
```

## Running

With the receiver plugged in:

```bash
.venv/bin/python -m gateway.app --port /dev/cu.usbmodemXXXX
```

Without hardware, pipe the simulator in:

```bash
python3 simulator/serial_sim.py | .venv/bin/python -m gateway.app --stdin
python3 simulator/serial_sim.py --fault warm | .venv/bin/python -m gateway.app --stdin   # temperature over the limit
python3 simulator/serial_sim.py --fault door | .venv/bin/python -m gateway.app --stdin   # door stays open
```

You can also run `--stdin` alone and paste lines by hand.

- Panel: http://127.0.0.1:8080
- Event page: http://127.0.0.1:8080/events (CSV at `/events.csv`)

Use `--panel-host 0.0.0.0` to open the panel from other devices on the LAN.
Readings and events are stored in `gateway/data/readings.db`.

## AI model (T09)

The model needs normal data first, so let the gateway run for at least a few
hours (a day is better) with the nodes or the simulator. Then:

```bash
.venv/bin/python -m gateway.train_anomaly fridge-1              # train and save gateway/models/fridge-1.joblib
.venv/bin/python -m gateway.train_anomaly fridge-1 --evaluate   # TC10 table: AI vs z-score
```

Do the same for `freezer-1`. The running gateway loads the models at start and
scores every 10 minutes. Without a model it just prints `no AI model ... yet`.
Results so far are in `docs/tests/member-b-tests.md`.

## CoreIOT setup

1. **Shared attributes** on fridge-1 and freezer-1: `temp_max`, `temp_delay_s`,
   `door_max_s` (numbers). The gateway fetches them when a node connects.
2. **Dashboard (T11):** Dashboards → Import dashboard →
   `coreiot/dashboard/cold_units_dashboard.json`. See `docs/coreiot/dashboard-guide.md`.
3. **Rule chain (T12/T13, Member A):** import `coreiot/rulechain/cold_unit_rule_chain.json`
   and set it as default rule chain on the `cold-unit` profile. See
   `docs/coreiot/rulechain-and-alerts.md`.

## Troubleshooting

- **Readings stop at night** – the Mac went to sleep and the USB link to the receiver
  dropped. Run `caffeinate -i` in another terminal while logging.

- **`panel failed (Address already in use)`** – an old gateway still holds port 8080.
  Find it with `lsof -i :8080` and stop it.
- **Changes in CoreIOT do not reach the gateway** – after 90 s without data the gateway
  disconnects the node, and CoreIOT stops sending attributes and RPC to it. Keep the
  simulator running, or paste a new line first.
- **`command FAILED ... (no ack)`** – expected when no node is listening (stdin or
  simulator). With real nodes, check the receiver and the node's ESP-NOW link.
- **Dashboard button gives "Request timeout"** – the rule chain on `cold-unit` needs
  the "RPC call request" node, and the node must be connected (see above).
- **No alarms in CoreIOT** – check that fridge-1 uses the `cold-unit` profile and that
  the rule chain has no "Start failure" notifications.
