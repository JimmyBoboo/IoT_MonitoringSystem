# Member A test plan: bring-up, TC2, TC3, TC4, TC8, TC9, 24-hour run

Tech Spec v2, section 10. Results here go into report chapter 4 (4.1 scenarios, 4.2 measurements). Fill in the empty cells as you test. Photograph or screen-record every run, because the demo video reuses the clips.

## 0. Automated checks (no hardware)

| Check | Command | Result |
| --- | --- | --- |
| Firmware logic, 20 scenarios, 215 checks, under the ESP-IDF 4.4 / 5.1 / 5.4 / 5.5 APIs | `firmware/test_host/run_tests.sh` | PASS (6 Dec 2026) |
| Rule chain graph and scripts, JS and TBEL variants, 128 checks | `cd coreiot/rulechain && python build_rulechain.py && node test_rulechain.js` | PASS (6 Dec 2026) |

These use mocks of the Arduino/ESP-IDF APIs, so they prove the firmware's own logic (timers, alarms, command handling, OTA bookkeeping, serial line format), not radio behaviour. Say so in the report.

## 1. Bring-up order (first hardware session, about 1 hour)

1. Lock the router to channel 6. Note its BSSID, the MAC printed on its label or shown in the admin page. Make three random keys (PMK, LMK for node 1, LMK for node 2), each with `python -c "import secrets; print(secrets.token_hex(16))"`.
2. **Receiver:** copy `secrets.h.example` to `secrets.h` (MACs can stay zero for now), then `pio run -e receiver -t upload`. The boot line shows `"mac":"…"`: put it in both nodes' `RECEIVER_MAC`.
3. **Node 1:** `secrets.h` with `NODE_ID 1`, then `pio run -e node -t upload` and `pio device monitor`. Type `mac`, and put the MAC in the receiver's `NODE1_MAC`.
4. Repeat for node 2, then reflash the receiver with both MACs.
5. On the receiver port you should see `{"node_id":1,"type":"telemetry",…}` lines. On the node, `status` shows `espnow ok N failed 0`.
   Then test the command path by typing JSON lines into the receiver's serial monitor (close the gateway first; only one program can own the port):

   ```json
   {"node_id":1,"cmd":"ping","cmd_seq":77}
   {"node_id":1,"cmd":"set_config","temp_max":13.0,"temp_delay_s":15,"door_max_s":20,"cmd_seq":78}
   {"node_id":1,"cmd":"set_config","temp_max":40,"cmd_seq":79}
   {"node_id":1,"cmd":"silence_alarm","cmd_seq":80}
   ```

   Expected: a `cmd_status` line with `"delivered":true`, then an `ack` with the same `cmd_seq` and `"ok":true`. The third line is refused by the receiver itself (`"error":"out_of_range"`).
6. Check the sensors: warm the SHT30 with your hand (temperature rises within 5 s), and move the magnet (door event line at once).
7. Check the local alarm: the default limit is 5.0 °C, so at room temperature the LED starts blinking 15 s after boot. A short BOOT press silences it. This is FR12 evidence.

If `[sensor] SHT30 NOT found` appears, check the RED I2C port, the cable, pins 11/12, and that ADDR is tied to GND (address 0x44). If no ESP-NOW arrives, check that the channel and the PMK/LMK match on all three boards and that the MACs are not swapped.

## TC2: ESP-NOW loss against distance (T06)

**Method.** Receiver on the PC running `python tools/tc2_espnow_loss.py --port <port> --node 1 --label "<place>"`. At each place, hold BOOT on the node for 3 s, then walk away; the burst starts 10 s later: 500 packets, 10 per second, **no retries**, so this is the raw radio delivery. The tool appends a row to `tc2_results.csv`. Also check that the I2C cable is under 1 m and the readings are stable.

| Place | Received / 500 | Delivery % | RSSI mean (min) dBm | Pass (≥ 95 % at 10 m) |
| --- | --- | --- | --- | --- |
| 1 m, line of sight | | | | |
| 5 m | | | | |
| 10 m | | | | |
| Node inside closed fridge, receiver 2 m away | | | | |
| Board outside, sensor cable through door seal | | | | |

With the normal 3 retries, application delivery is higher than these raw numbers. Show the node's `status` counters (`ok`, `failed`, `retries`) after the 24-hour run as the second figure.

## TC3: high-temperature alarm (T12, T13)

**Setup.** Shared attributes `temp_max = 5.0` and `temp_delay_s = 15` on fridge-1; gateway running; Telegram chat open on the phone.

**Method.** Warm the SHT30 (hand, or take the node out of the fridge). Note the time on the node's serial log or the dashboard when the temperature first crosses 5.0 °C (t0), and when the Telegram message arrives (t1). The message itself states "Above the limit for X s", which is the cloud-side time from breach to alarm. Do it 3 times.

| Run | t0 breach | Alarm "above limit for" (s) | t1 Telegram | t1 − t0 (s) | t1 − t0 − 15 (s, NFR1 < 60) |
| --- | --- | --- | --- | --- | --- |
| 1 | | | | | |
| 2 | | | | | |
| 3 | | | | | |

Expected: t1 − t0 is about 15–25 s. The node reports every 5 s once over the limit, and the gateway adds its forwarding delay. Then cool the sensor and check the "CLEARED" message.

## TC4: door-open alarm (T12, T13)

**Method.** Open the door (move the magnet away) and keep it open for 30 s, with `door_max_s = 20`. Note the door-event time on the receiver log and the Telegram time. Close it and check "CLEARED".

| Run | Door opened | Telegram DoorOpen | Delay (s), expected ~20–25 | Cleared after closing (s) |
| --- | --- | --- | --- | --- |
| 1 | | | | |
| 2 | | | | |

## TC8: OTA update (T14)

Follow `docs/coreiot/ota-guide.md`. Measure the time from `start_ota` (or typing `ota`) to `confirmed by the first ESP-NOW delivery`.

| Run | Path (serial / gateway) | From build → to build | Bytes | Download ms (node log) | Total s until confirmed | fw_state on CoreIOT |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | serial | 1 → 2 | | | | |
| 2 | gateway | 2 → … | | | | |
| 3 | rollback demo | → 3 → back | | | | FAILED + fw_error |

Also record the rollback mode printed at boot (`bootloader` or `software`): ______

## TC9: node failure (T08, T12)

**Setup.** Server attribute `inactivityTimeout = 90000` on fridge-1.

**Method.** Unplug fridge-1's node. Note the unplug time, the time of the gateway's `disconnect` (Member B log), the `NodeOffline` alarm time on CoreIOT, and the Telegram time. Plug the node back in and check the "CLEARED" message.

| Run | Unplugged | Gateway disconnect (+s) | NodeOffline alarm (+s) | Telegram (+s) | Cleared after re-plug (s) |
| --- | --- | --- | --- | --- | --- |
| 1 | | | | | |

If the alarm comes clearly later than 90 s, write down the observed figure. CoreIOT checks device activity on its own schedule, so say that in the evaluation (4.3) rather than tuning the number.

## 24-hour run (report evidence and T09 training data)

The calendar planned this run for 4 December, so **start it today**. Member B needs data on 8 December.

1. Both nodes on USB adapters in the real fridge and freezer (or one fridge and one cooler box), boards outside, sensor cables inside.
2. The receiver on a PC that stays on. If the gateway can store data, let it run. Otherwise log with `python tools/serial_logger.py --port <port> --out logs/run_24h.jsonl`.
3. Open the door a few times on purpose and write down when (realistic door patterns for T09).
4. Afterwards: count telemetry lines per node (expected about 2 per minute plus fast periods), gaps in `seq`, and the receiver `stats` lines. Hand the JSONL file to Member B.

| Item | fridge-1 | freezer-1 |
| --- | --- | --- |
| Start / end | | |
| Telemetry lines received | | |
| Seq gaps (lost after retries) | | |
| Min / max / mean temperature | | |
| Door openings | | |
| Alarms raised (type: count) | | |
