# CoreIOT setup: RuleChain (T12) and alerts (T13)

Member A. Tech Spec v2, section 7.6. Everything here is done in the CoreIOT web UI (`app.coreiot.io`, Tenant administrator).

The rule chain **Cold Unit** raises and clears four alarms, keeps the thresholds in sync, and sends every new or cleared alarm to Telegram.

| Alarm | Severity | Raised when | Cleared when |
| --- | --- | --- | --- |
| `HighTemperature` | Critical | `temperature > temp_max` for `temp_delay_s` | temperature back at or below `temp_max` |
| `DoorOpen` | Major | `door_open` for `door_max_s` | door closed |
| `AnomalyDetected` | Warning | gateway sends `ai_event` (T09) | `anomaly_score` arrives without `ai_event` |
| `NodeOffline` | Critical | gateway sends `node_online:false` after 90 s without data (backup: CoreIOT inactivity event) | `node_online:true` / data arrives again |

Readings that the gateway replays from its buffer carry `backfill:true`; both switches skip them, and also skip a reading older than the running breach, so an outage replay never raises a late, false alarm.

The fourth smart feature is threshold sync (FR14). When `temp_max_req` arrives as a client attribute, the chain checks that it is within −30 to 15 °C and saves it as the shared attribute `temp_max`. CoreIOT then pushes the new value to the gateway, and the gateway forwards it to the node.

The nodes report every 5 s while a threshold is exceeded or the door is open, so each check runs within 5 s of its delay window ending.

## What the files are

| File | Purpose |
| --- | --- |
| `coreiot/rulechain/rule_scripts.txt` | The script of every script node, in TBEL (used) and JavaScript (spare), one `// ===== name.ext =====` section each |
| `coreiot/rulechain/build_rulechain.py` | Wires the scripts into the importable JSON |
| `coreiot/rulechain/cold_unit_rule_chain.json` | Importable rule chain with placeholders for the Telegram bot |
| `coreiot/rulechain/test_rulechain.js` | Offline test: runs the real graph and scripts, 128 checks |

## Before you start

These steps depend on Member B:

1. **Device profile `cold-unit` exists (T11).** It is created automatically when the gateway connects a node with `{"device":"fridge-1","type":"cold-unit"}` on `v1/gateway/connect`. Without `"type"`, the nodes land in the `default` profile and this chain never runs for them.
2. **`fridge-1` and `freezer-1` exist** under the gateway device.

For RuleChain work before the gateway is ready, create a test device `fridge-test` with profile `cold-unit` and drive it with `tools/coreiot_device_sim.py` (see the last section).

## 1. Create the Telegram bot (5 minutes)

1. In Telegram, open **@BotFather**, send `/newbot`, and pick a name. Copy the token it returns, which looks like `123456789:AA...`.
2. Send any message to your new bot, then open `https://api.telegram.org/bot<TOKEN>/getUpdates` in a browser. The number at `"chat":{"id":...}` is your chat id. For a group: add the bot to the group, post one message, and use the negative id that appears.
3. Build the chain with your values (the output file is gitignored, because the token is a secret):

```bash
cd coreiot/rulechain
python build_rulechain.py --bot-token 123456789:AA... --chat-id 987654321 -o cold_unit.local.json
```

## 2. Import and attach the rule chain

1. **Rule chains → + → Import rule chain**, choose `cold_unit.local.json`, then click **Apply** (top right).
2. **Profiles → Device profiles → cold-unit → Edit → Default rule chain: Cold Unit → Save.**

   The Root rule chain stays as it is. Messages from devices of this profile now go to Cold Unit, which saves telemetry and attributes itself.
3. In Cold Unit, open any script node and click **Test** with a sample message. If CoreIOT reports a TBEL error, switch that node's language to **JavaScript**; the JS version of the same script is already filled in.

If the import itself is refused (an older ThingsBoard version may use other config keys), build the chain by hand from the table in section 6. The script code is the same.

## 3. Set the attributes on each device

On **fridge-1** and **freezer-1**, open **Attributes**:

| Scope | Key | fridge-1 | freezer-1 | Note |
| --- | --- | --- | --- | --- |
| Shared | `temp_max` | `5.0` | `-15.0` | °C, source of truth |
| Shared | `temp_delay_s` | `15` | `15` | demo; report states 300 |
| Shared | `door_max_s` | `20` | `20` | demo; report states 120 |
| Server | `inactivityTimeout` | `90000` | `90000` | ms; enables `NodeOffline` (TC9) |

Missing shared attributes fall back to the same defaults inside the scripts. Set them anyway: the gateway needs them for `set_config`.

`NodeOffline` timing depends on how often CoreIOT checks device activity. Measure it in TC9 and report the value you get; it can be some time longer than 90 s.

## 4. Alarm widgets and the backup alert channel

- **Dashboard (Member B, T11):** add an **Alarms table** widget filtered by the two devices, so TC3/TC4 can be filmed on the dashboard as well as on the phone.
- **Backup for T13:** if Telegram is blocked on the network, use the notification center (**Notification center → Rules → + → Trigger: Alarm**, alarm types as above, recipients: tenant administrators, delivery: email). This does not touch the rule chain.

## 5. Test without hardware

With `fridge-test` (profile `cold-unit`, attributes as in step 3), run:

```bash
pip install "paho-mqtt>=2.0"
python tools/coreiot_device_sim.py --token <fridge-test token> --scenario high_temp
python tools/coreiot_device_sim.py --token <fridge-test token> --scenario door
python tools/coreiot_device_sim.py --token <fridge-test token> --scenario sync
python tools/coreiot_device_sim.py --token <fridge-test token> --scenario offline
```

The tool prints a timestamp for every step, so you can read the latency off the Telegram message. The `sync` scenario prints how long the round trip took from `temp_max_req` to the shared attribute coming back.

Turn on **Debug mode** on a node (rule chain editor → node → Debug) to see each message and relation it took. Debug output is kept only for a short time, so take screenshots for the report while it is on.

## 6. Manual build reference

Use this if the import fails. The scripts are the sections of `coreiot/rulechain/rule_scripts.txt` (a name such as `temp_switch` in the table means the section `temp_switch.tbel`).

| # | Node (type) | Configuration | Outgoing links |
| --- | --- | --- | --- |
| 1 | Message type (Message Type Switch) | — | Post telemetry → 2, 4, 16, 27 · Post attributes → 3, 19 · Inactivity Event → 22 · Activity Event → 23 |
| 2 | Save telemetry (Save Timeseries) | defaults | — |
| 3 | Save client attributes (Save attributes) | Client scope, only on change | — |
| 4 | Get thresholds (Originator attributes) | shared: temp_max, temp_delay_s, door_max_s · server: breach_since, door_since · to metadata · no failure if absent | Success → 5, 10 |
| 5 | Evaluate temperature (Switch) | `temp_switch` | Breach started → 6 · Alarm → 8 · Back to normal → 7, 9 · Normal → 9 |
| 6 | Set breach_since (Script transform) | `set_breach_since` | Success → 15 |
| 7 | Reset breach_since (Script transform) | `reset_breach_since` | Success → 15 |
| 8 | Create HighTemperature (Create alarm) | Critical, details `details_temp` | Created → 24 |
| 9 | Clear HighTemperature (Clear alarm) | | Cleared → 25 |
| 10 | Evaluate door (Switch) | `door_switch` | Door opened → 11 · Alarm → 13 · Door closed → 12, 14 · Closed → 14 |
| 11 | Set door_since (Script transform) | `set_door_since` | Success → 15 |
| 12 | Reset door_since (Script transform) | `reset_door_since` | Success → 15 |
| 13 | Create DoorOpen (Create alarm) | Major, details `details_door` | Created → 24 |
| 14 | Clear DoorOpen (Clear alarm) | | Cleared → 25 |
| 15 | Save breach timers (Save attributes) | Server scope | — |
| 16 | Evaluate AI result (Switch) | `ai_switch` | Anomaly → 17 · No anomaly → 18 |
| 17 | Create AnomalyDetected (Create alarm) | Warning, details `details_ai` | Created → 24 |
| 18 | Clear AnomalyDetected (Clear alarm) | | Cleared → 25 |
| 19 | temp_max_req in range? (Script filter) | `sync_filter` | True → 20 |
| 20 | temp_max_req → temp_max (Script transform) | `sync_transform` | Success → 21 |
| 21 | Save shared temp_max (Save attributes) | Shared scope, notify device, **save every time** (not only on change) | — |
| 22 | Create NodeOffline (Create alarm) | Critical | Created → 24 |
| 23 | Clear NodeOffline (Clear alarm) | | Cleared → 25 |
| 24 | Telegram text (raised) (Script transform) | `telegram_raised` | Success → 26 |
| 25 | Telegram text (cleared) (Script transform) | `telegram_cleared` | Success → 26 |
| 26 | Send Telegram (REST API call) | POST `https://api.telegram.org/bot<TOKEN>/sendMessage`, header `Content-Type: application/json` | — |
| 27 | Evaluate node_online (Switch) | `liveness_switch` | Offline → 22 · Online → 23 |

The transforms that feed a **Save attributes** node return `msgType: "POST_ATTRIBUTES_REQUEST"`, because that node accepts only this message type.
