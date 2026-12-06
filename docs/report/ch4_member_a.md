# CHAPTER 4. SYSTEM MEASUREMENT AND TESTING: Member A parts

> Draft by Member A, 6 December 2026. Fill in the measured values from `docs/tests/member-a-tests.md`. Member B adds TC1, TC5, TC6, TC7 and TC10.

## 4.1. Test Environment and Scenarios

**Environment.**

- Two YoloUNO nodes on 5 V adapters, at a refrigerator (`fridge-1`) and a freezer (`freezer-1`), boards outside, DHT20 inside.
- Receiver on the gateway PC by USB.
- Router locked to channel 6.
- CoreIOT cloud (`app.coreiot.io`), Telegram on a phone.
- Demo delays `temp_delay_s` = 15 s and `door_max_s` = 20 s; operating values would be 300 s and 120 s.

**Automated tests before the hardware.**

| Suite | What it covers | Result |
| --- | --- | --- |
| Firmware host tests (`firmware/test_host`) | DHT20 decoding and CRC, reporting schedule, door debounce, local alarm, commands and acks, config reports, TC2 burst, OTA download/checksum/trial/rollback paths, WiFi fallback; compiled against the ESP-IDF 4.4, 5.1, 5.4 (pinned toolchain) and 5.5 APIs | 20 scenarios, 215 checks, all pass |
| Rule chain test (`coreiot/rulechain/test_rulechain.js`) | Graph wiring and every script, in JS and TBEL syntax: delayed alarms, clearing, short spikes ignored, defaults, sync without loops, backfill and out-of-order readings ignored, AI, offline, Telegram text | 128 checks, all pass |

These replace the board and the cloud with mocks, so they verify our logic, not radio range or CoreIOT timing. The scenarios below measure those.

*Table 4.1. Member A test scenarios*

| ID | Scenario | Pass criterion | Measured value |
| --- | --- | --- | --- |
| TC2 | 500-packet burst without retries at 1, 5, 10 m and through the fridge door | ≥ 95 % at 10 m | delivery %, RSSI |
| TC3 | Warm the fridge sensor above 5 °C | Alarm after `temp_delay_s`, Telegram received | seconds breach → Telegram |
| TC4 | Door open longer than `door_max_s` | Alarm raised, cleared on closing | seconds open → Telegram |
| TC8 | OTA build 1 → 2 from CoreIOT; rollback demo with build 3 | Node reports the new `fw_build` and still sends data; bad image rolls back | update duration |
| TC9 | Unplug a node | `NodeOffline` after about 90 s | seconds to alarm |
| 24 h | Real fridge and freezer for 24 hours | Continuous data, few losses | lines, seq gaps, min/max |

## 4.2. Measurement Results

*Table 4.2. TC2: ESP-NOW delivery without retries*

| Place | Delivery (of 500) | RSSI mean (min) dBm |
| --- | --- | --- |
| 1 m | … | … |
| 5 m | … | … |
| 10 m | … | … |
| Through closed fridge door | … | … |

*Table 4.3. Alarm latency (TC3, TC4, TC9), 3 runs each, mean (min–max)*

| Case | Delay window | Breach → alarm (s) | Breach → Telegram (s) | Latency after window (s), NFR1 < 60 |
| --- | --- | --- | --- | --- |
| HighTemperature | 15 s | … | … | … |
| DoorOpen | 20 s | … | … | … |
| NodeOffline | 90 s | … | … | … |

*Table 4.4. OTA (TC8)*

| Run | Image size | Download time | Total until confirmed | Result |
| --- | --- | --- | --- | --- |
| 1 → 2 (serial trigger) | … | … | … | UPDATED |
| 2 → 3 (gateway trigger) | … | … | … | UPDATED |
| → 3 rollback demo | … | … | … | FAILED, back to … |

`[Figure 4.1. 24-hour temperature curves of the fridge and freezer with door openings marked]`

## 4.3. Evaluation

*(Write after measuring. Points to cover:)*

- Delivery at 10 m against NFR4, and the gain from the 3 retries: compare raw TC2 with the node's `ok/failed/retries` counters after 24 h.
- Alarm latency against NFR1. Expected: the delay window plus up to one 5 s reporting period plus gateway and Telegram delay, a few seconds.
- `NodeOffline` timing depends on CoreIOT's activity check interval, not on our code. Report the observed value honestly.
- OTA: download speed over the router; the rollback mode found on the YoloUNO (bootloader or software); that the rollback demo proves a faulty image cannot strand a node.
- Limitations seen: DHT20 humidity in the freezer, the I2C cable length limit, the single channel shared by all links.
