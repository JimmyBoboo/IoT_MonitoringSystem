# Setup and user guide

From empty boards to a running system. Run all commands from the repository root unless a step says `cd`.

## 1. What you need

- 3 YoloUNO (ESP32-S3) boards: two nodes and one receiver, all on USB power.
- Per node: one SHT30 sensor, one magnetic reed switch for the door, one LED module.
- A router on a fixed WiFi channel (we used channel 9 at home). Only the node web page and OTA use it.
- A PC for the gateway with Python 3.10+ and PlatformIO, that can reach `app.coreiot.io` on port 1883.
- A CoreIOT account.

## 2. Wiring (each node)

| Part | Node pin |
| --- | --- |
| SHT30 VCC / GND | 3V3 / GND |
| SHT30 SDA / SCL | GPIO 11 / GPIO 12 (same I2C port as Lab 3), ADDR to GND (address 0x44) |
| Reed switch | D3 (GPIO 6) and GND, internal pull-up |
| LED module signal | D4 (GPIO 7), set with `-D PIN_LED=7` in `platformio.ini` |
| Buzzer (optional) | not fitted; set `PIN_BUZZER` in `config.h` if you add one |

Keep the I2C cable under 1 m. Mount the board outside the cold unit and run only the sensor cable inside, past the door seal. The magnet goes on the door and the reed switch on the frame. The receiver only needs USB to the gateway PC.

## 3. Firmware

Copy the secrets template in both projects. The copies are gitignored.

```bash
cp firmware/node/include/secrets.h.example     firmware/node/include/secrets.h
cp firmware/receiver/include/secrets.h.example firmware/receiver/include/secrets.h
```

Fill in:

- `WIFI_CHANNEL`: the router channel, the same in all three boards.
- `WIFI_SSID`, `WIFI_PASS`, `NODE_AP_PASS` (node only).
- ESP-NOW keys: one PMK for all boards and one LMK per node. Make them with `python3 -c "import secrets; print(secrets.token_hex(16))"`.
- `RECEIVER_MAC` in the node, and `NODE1_MAC` / `NODE2_MAC` in the receiver. Each board prints its MAC at boot (on a node, type `mac` in the serial monitor).
- `COREIOT_TOKEN`: the node's own device token (fridge-1 or freezer-1), only used for OTA.
- `WEB_PIN`: PIN for changing the threshold on the node page.

Flash the receiver first, then each node with `NODE_ID 1` (fridge-1) and `NODE_ID 2` (freezer-1):

```bash
cd firmware/receiver && pio run -e receiver -t upload
cd firmware/node     && pio run -e node -t upload && pio device monitor
```

We flash the YoloUNO with the generic `node` / `receiver` environments. Type `help` in the node monitor for the console commands (`status`, `mac`, `tmax`, `silence`, ...). Bring-up and the receiver command test are described step by step in [tests/member-a-tests.md](tests/member-a-tests.md).

Host tests without boards: `firmware/test_host/run_tests.sh`.

## 4. CoreIOT

1. Create a device for the gateway and turn on **Is gateway**. Copy its access token.
2. Create the device profile `cold-unit`. The gateway creates `fridge-1` and `freezer-1` with this profile the first time it sends data.
3. Import the rule chain `coreiot/rulechain/cold_unit_rule_chain.json` and set it as the rule chain of `cold-unit`. Telegram setup: [coreiot/rulechain-and-alerts.md](coreiot/rulechain-and-alerts.md).
4. Set the shared attributes `temp_max`, `temp_delay_s` and `door_max_s` on both units (the dashboard form can do this).
5. Import the dashboard `coreiot/dashboard/cold_units_dashboard.json`. See [coreiot/dashboard-guide.md](coreiot/dashboard-guide.md).

## 5. Gateway

```bash
python3 -m venv .venv
.venv/bin/pip install -r gateway/requirements.txt
cp gateway/.env.example gateway/.env
```

Edit `gateway/.env` and put the gateway token in `GATEWAY_TOKEN`. Never commit this file. Check the connection once:

```bash
.venv/bin/python -m gateway.probe_coreiot
```

Plug the receiver into the PC and start the gateway with its port:

```bash
ls /dev/cu.usbmodem*                                   # find the receiver on macOS
.venv/bin/python -m gateway.app --port /dev/cu.usbmodemXXXX
```

On Linux the port is usually `/dev/ttyACM0` or `/dev/ttyUSB0`. Only one program can own the port, so close the PlatformIO monitor first. Without a token the gateway still runs: it logs locally and serves the panel.

Without boards, use the simulator:

```bash
python3 simulator/serial_sim.py | .venv/bin/python -m gateway.app --stdin
python3 simulator/serial_sim.py --fault warm | .venv/bin/python -m gateway.app --stdin
python3 simulator/serial_sim.py --fault door | .venv/bin/python -m gateway.app --stdin
```

Keep the Mac awake while logging (for example `caffeinate -i` in another terminal). When the Mac sleeps, the USB link to the receiver drops and readings are lost.

## 6. Using the system

**Local panel** – http://127.0.0.1:8080. Latest values per unit, 3-hour graph, form to change `temp_max`, button to silence the local alarm, and the last commands with their result. Works without internet.

**Event page** – http://127.0.0.1:8080/events. One row per event (unit, type, start, end, peak). Download with `/events.csv`.

**Node web page** – on a phone, join the WiFi `ColdNode-1` (fridge) or `ColdNode-2` (freezer) with `NODE_AP_PASS`, and open http://192.168.4.1. The page shows live values. Changing `temp_max` needs the PIN. The change goes through CoreIOT and comes back to the node, the panel and the dashboard.

**CoreIOT dashboard** – "Cold units" lists both units and active alarms. Click a unit for graphs and the threshold form. Alarms are also sent to Telegram.

**Alarms** – the node raises its local LED alarm after `temp_delay_s` over the limit or `door_max_s` with the door open, even if the gateway is down. A short press on BOOT, the silence button on the panel or the node page silences it.

## 7. Training the AI model

The model needs normal data from your own units. Let the gateway run with both nodes for several hours, a full day or more is better. Then:

```bash
.venv/bin/python -m gateway.train_anomaly fridge-1
.venv/bin/python -m gateway.train_anomaly freezer-1
```

The models are saved in `gateway/models/`. Restart the gateway to load them. It scores every 10 minutes and prints `ai <device> anomaly_score=...`.

For TC10, run with `--evaluate`. It trains on the first 70 % and tests injected faults on the rest:

```bash
.venv/bin/python -m gateway.train_anomaly fridge-1 --evaluate
```

## 8. Troubleshooting

See also [gateway/README.md](../gateway/README.md#troubleshooting).

- **No lines from the receiver** – wrong port, or the PlatformIO monitor still has it open.
- **Node shows `espnow failed`** – the receiver and the node use different channels or keys, or the MAC in the allow-list is wrong.
- **Node page does not open** – check that the phone is on `ColdNode-<id>` and not on mobile data only.
- **`panel failed (Address already in use)`** – an old gateway still runs. `lsof -i :8080` and stop it.
- **Dashboard change does not reach the node** – the node has been silent for 90 s, so the gateway disconnected it. It reconnects on the next reading.
