# Member B tests: TC1, TC5, TC6, TC7, TC10

Tech Spec v2, section 10. Run on the real boards (two nodes, receiver, gateway on a MacBook) on 8–9 December 2026, with the demo delays (15 s / 20 s). TC10 was run on 16 December. Results go into report chapter 4.

## Summary

| TC | Scenario | Pass criterion | Measured | Result |
| --- | --- | --- | --- | --- |
| TC1 | Normal telemetry, both nodes for 1 hour | Data on CoreIOT and local panel | 100 % received in one continuous hour | Pass |
| TC5 | Change `temp_max` on the CoreIOT dashboard | Node page and local panel show the new value | Under 2 s from click to node | Pass |
| TC6 | Gateway PC offline, use the local panel | Control and display work; data uploaded after reconnect | 70 buffered readings uploaded | Pass |
| TC7 | Change the threshold on the node page from a phone | Change reaches CoreIOT through the RuleChain | Under 1 s from submit to CoreIOT | Pass |
| TC10 | Replay recorded data with injected faults | Faults flagged; fewer false alarms than the z-score baseline | Fridge AI 10/0/8 of 10, freezer 0/0/0; 0 false alarms (see below) | Partly met |

Extra check: door alarm. Door left open longer than `door_max_s` → alarm on CoreIOT and the node, cleared when the door closed. Pass. Note: the node LED does not blink for the door alarm, only for the temperature alarm.

## TC1 – Normal telemetry

**How.** Both nodes in their units and the gateway on the receiver port, from 22:41 on 8 December to 03:08 on 9 December (about 4.4 hours). Received readings were counted in `gateway/data/readings.db` and compared with the number the nodes sent in the same time.

**Result.** In the hour 01:30–02:30 every reading arrived:

| Unit | Received / sent | Delivery |
| --- | --- | --- |
| fridge-1 | 377 / 377 | 100 % |
| freezer-1 | 453 / 453 | 100 % |

Over the whole 4.4-hour run the delivery was lower (about 60 %). The gaps happened when the Mac went to sleep and the USB connection to the receiver dropped, not in the radio link. Fix for longer runs: keep the PC awake (`caffeinate -i`) or run the gateway on a machine that does not sleep.

## TC5 – Threshold from the dashboard

**How.** Changed `temp_max` for fridge-1 in the threshold form on the "Cold units" dashboard and watched the gateway log, the local panel and the node web page.

**Result.** The gateway log showed `set_config` with the new value, and the panel and the node page showed the new value in under 2 s (it looked instant). Pass.

## TC6 – Local control offline

**How.** Disconnected the gateway PC from the internet while the nodes kept running. Used the local panel to read values and change the threshold. Reconnected after a few minutes.

**Result.** The panel kept working without internet. The gateway printed `CoreIOT offline: buffering readings in SQLite`. After reconnect it uploaded 70 buffered readings with their original timestamps (`backfill`), so the graph on CoreIOT has no gap. Pass.

## TC7 – Node web page

**How.** Joined `ColdNode-1` on a phone, opened `http://192.168.4.1`, entered the PIN and a new `temp_max`.

**Result.** The request reached CoreIOT as `temp_max_req`, the RuleChain saved it as the shared `temp_max`, and it showed on the dashboard in under 1 s. The change is not possible without the PIN. Pass.

## TC10 – AI anomaly detection

Run on 16 December 2026 on the first part of the 24-hour run: 15 December 18:45 to 16 December 13:35 (local time, UTC+7), about 18.8 hours per unit, before the gateway was restarted with the final models.

**How.** `python -m gateway.train_anomaly <device> --since "2026-12-15 18:45" --evaluate`. It trains on the first 70 % of the data, injects 10 faults of each type (unplugged, door ajar, sensor warmed) into the last 30 % (5–6 hours), and compares the Isolation Forest with the z-score baseline. To repeat it now, stop the data at 13:35, otherwise the tests from the afternoon of 16 December are included:

```bash
.venv/bin/python -c "from datetime import datetime as D;from gateway import buffer,train_anomaly as t;buffer.open_db('gateway/data/readings.db');s=D(2026,12,15,18,45).timestamp()*1000;u=D(2026,12,16,13,35).timestamp()*1000;[(print('\n=====',n),t.evaluate(n,buffer.readings_for(i,s,u),10)) for i,n in [(1,'fridge-1'),(2,'freezer-1')]]"
```

**Result.**

| Unit | Fault | AI detected | z-score detected |
| --- | --- | --- | --- |
| fridge-1 | unplugged | 10/10 | 10/10 |
| fridge-1 | door_ajar | 0/10 | 0/10 |
| fridge-1 | sensor_warmed | 8/10 | 10/10 |
| fridge-1 | false alarms / day | 0 | 0 |
| freezer-1 | unplugged | 0/10 | 0/10 |
| freezer-1 | door_ajar | 0/10 | 0/10 |
| freezer-1 | sensor_warmed | 0/10 | 0/10 |
| freezer-1 | false alarms / day | 0 | 0 |

**Why.**
- The freezer's normal hourly cycle (about −16.7 to −12.1 °C) is bigger than the injected faults (+2.5 to +3 °C), and a rise to +0.4 °C at about 03:00 is in the training data. Both methods learn that a few degrees warmer is normal.
- There were no door openings in the training data, so the door features are always 0 and the model cannot use them. `door_ajar` only adds 0.75 °C.
- `sensor_warmed` on the fridge moves between 6 and 10 of 10 if the end of the data is moved a few minutes, so 8/10 is not a stable number.
- The test part is under 6 hours per unit, so 0 false alarms is a weak result.

**Result: partly met.** The AI finds large faults on the fridge, but it is not better than the z-score baseline and does not work for the freezer or for doors with this data. We kept these numbers and did not change the fault sizes. More normal data with normal door use is needed. Report sections 3.5 and 4.2 explain this in more detail.
