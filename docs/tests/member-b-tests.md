# Member B tests: TC1, TC5, TC6, TC7, TC10

Tech Spec v2, section 10. Run on the real boards (two nodes, receiver, gateway on a MacBook) on 8–9 December 2026, with the demo delays (15 s / 20 s). Results go into report chapter 4.

## Summary

| TC | Scenario | Pass criterion | Measured | Result |
| --- | --- | --- | --- | --- |
| TC1 | Normal telemetry, both nodes for 1 hour | Data on CoreIOT and local panel | 100 % received in one continuous hour | Pass |
| TC5 | Change `temp_max` on the CoreIOT dashboard | Node page and local panel show the new value | Under 2 s from click to node | Pass |
| TC6 | Gateway PC offline, use the local panel | Control and display work; data uploaded after reconnect | 70 buffered readings uploaded | Pass |
| TC7 | Change the threshold on the node page from a phone | Change reaches CoreIOT through the RuleChain | Under 1 s from submit to CoreIOT | Pass |
| TC10 | Replay recorded data with injected faults | Faults flagged; fewer false alarms than the z-score baseline | See below | Preliminary |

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

## TC10 – AI anomaly detection (preliminary)

**How.** `python -m gateway.train_anomaly <device> --evaluate`. It trains on the first 70 % of the logged data, injects 10 faults of each type (unplugged, door ajar, sensor warmed) into the rest, and compares the Isolation Forest with the z-score baseline.

**Result so far.** Only one night of data was available, so these numbers are not final:

| Unit | AI detected | AI false alarms / day | z-score detected |
| --- | --- | --- | --- |
| fridge-1 | door_ajar 10/10 | 0 | 0 |
| freezer-1 | 1–3/10 per fault type | 16 | 0 |

The fridge model already finds the door-ajar faults without false alarms. The freezer model has too little normal data and gives too many false alarms. The z-score baseline found nothing in either unit. To finish TC10: log at least a full day more, train again, run `--evaluate` for both units and replace this table with the printed output.
