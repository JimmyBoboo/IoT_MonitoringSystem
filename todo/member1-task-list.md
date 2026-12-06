# Task list for Member 1 (Member A – Devices & alerts)

Based on Tech Spec v2.1 (`/mnt/project-files/specs/TechSpec_v2.1.pdf`, identical to v2) and the repo `JimmyBoboo/IoT_MonitoringSystem` as of 2 December 2026 (commit `32e7349`). Companion list for Member 2: `member2-oppgaveliste.md`.

## Progress update (6 December 2026)

Code for every Member A item below is written and tested on the PC (`firmware/test_host/run_tests.sh`: 20 scenarios, 215 checks; `coreiot/rulechain/test_rulechain.js`: 128 checks). Still to do needs the boards, CoreIOT or the other member.

| # | Item | Status |
| --- | --- | --- |
| 1 | Board check | Generic `node`/`receiver` envs build out of the box; `*_yolo` envs need `boards/yolo_uno.json` from the Lab template. **Run `pio run` once on your PC.** |
| 2 | FR1 `sensor.cpp` | Done (non-blocking DHT20 with CRC, reed IRQ + 50 ms debounce) |
| 3 | Direct-to-CoreIOT test node | Done as `tools/coreiot_device_sim.py` (Lab 1 style). **Run it against a `fridge-test` device** |
| 4–5 | T12 first alarm, T13 notification | Done: `coreiot/rulechain/` + `docs/coreiot/rulechain-and-alerts.md`. **Import on CoreIOT, create Telegram bot** |
| 6 | Rollback enabled? | Firmware prints `rollback: bootloader/software` at boot and works either way. **Note the value** |
| 7 | T15 question | **Send it** (joint) |
| 8 | `wifi_link.cpp` | Done (AP+STA, fixed channel/BSSID, 10 s AP fallback, wrong-channel guard) |
| 9 | T06 `espnow_link.cpp` | Done (PMK/LMK, 3 retries) |
| 10 | Downlink on the node | Done (`set_config`, `silence_alarm`, `start_ota`, `ping`, acks, duplicate `cmd_seq`) |
| 11 | Receiver `main.cpp` | Done (allow-list, RSSI, JSON both ways, `cmd_status`, stats). **Fill in MACs** |
| 12 | T14 first OTA test | Code done + `docs/coreiot/ota-guide.md`. **Run it on one node today** |
| 13 | End to end with Member 2 | Waiting for the gateway |
| 14 | 24-hour run | **Start tonight** with `tools/serial_logger.py` if the gateway is not ready |
| 15–18 | T12 sync, DoorOpen, AnomalyDetected, NodeOffline | Done in the rule chain |
| 19 | OTA through the gateway | Node side done; contract for Member 2 in `docs/message-format.md` |
| 20 | FR12 local LED/buzzer | Done (silence by command or short BOOT press) |
| 21 | Config report | Done; `node_api.h` gives Member 2 the getters and `node_request_temp_max()` |
| 22–27 | TC2, TC3, TC4, TC8, TC9, clips | Procedures and result tables in `docs/tests/member-a-tests.md`; TC2 tool in `tools/`; shot list in `docs/demo/shot-list.md` |
| 28–31 | Report | Drafts in `docs/report/` (chapter 2, chapter 5, own parts of 3–4, self-assessment) |

All three "Things to agree with Member 2" are answered in `docs/message-format.md` (Extensions). Member 2 should review that section.

## What the spec assigns to Member A (section 11)

| Area | Tasks |
| --- | --- |
| Firmware | DHT20 reading, reed switch, LED/buzzer (**FR1, FR12**); ESP-NOW + encryption and receiver firmware (**T06**); WiFi/channel-lock module |
| CoreIOT | RuleChain + threshold sync (**T12**); alerts (**T13**); OTA (**T14**) |
| Points | 1.5 + 2.0 + 1.0 + 0.5 = 5.0 |
| Test cases | TC2, TC3, TC4, TC8, TC9, 24-hour run |
| Report | Chapter 2 (analysis, mapping table), own parts of ch. 3–4, self-assessment table, chapter 5 |
| Demo video | Recording and editing |

## Status in the repo

**Done**
- Folder layout, PlatformIO projects for `firmware/node` and `firmware/receiver`.
- Frozen message format: `docs/message-format.md` and both `protocol.h` copies (20/12 bytes, checked with `static_assert`), command and status constants, demo/operating delays.
- Header files describing each module (`sensor.h`, `espnow_link.h`, `wifi_link.h`, `ota_update.h`), `secrets.h.example`.
- `main.cpp` with the init order from spec 7.1.

**Not done** – every function body is a TODO: `sensor.cpp`, `espnow_link.cpp`, `wifi_link.cpp`, `ota_update.cpp`, and the receiver `main.cpp` (MACs still `00:00:…`). Nothing exists yet on CoreIOT (RuleChain, alarms, notifications, OTA package).

## Tasks in order

Dates follow the build calendar in the README (delivery 10 December).

### 1. Now / 3 December – first alarm without the gateway (week 12)
1. **Board check:** confirm the PlatformIO board id for the YoloUNO (`esp32-s3-devkitc-1` is a placeholder) and that both projects build.
2. **FR1: `sensor.cpp`** – DHT20 on I2C GPIO 11/12 (reuse Lab 3 driver), read every 30 s; reed switch on interrupt with 50 ms debounce; `temp_max` in Preferences.
3. **Direct-to-CoreIOT test node** (Lab 1 style, temporary): one node publishes `temperature`, `humidity`, `door_open` straight to its own CoreIOT device, so you can build RuleChain without waiting for the gateway.
4. **T12: first RuleChain alarm** – message type switch; telemetry branch enriched with `temp_max` and `temp_delay_s`; script node stores `breach_since`, raises `HighTemperature` after `temp_delay_s`, clears it below threshold.
5. **T13: first notification** (email or Telegram) with unit, value and time. Answer the open question of which channel works best on CoreIOT.
6. **Answer the open question:** does the Arduino-ESP32 bootloader on the YoloUNO have app rollback enabled? (Needed before OTA work.)
7. Send the T15 question to the lecturer (joint task).

### 2. 4–5 December – radio links and first OTA (week 13)
8. **WiFi/channel-lock module (`wifi_link.cpp`)** – AP+STA; `WiFi.begin(ssid, pass, channel, bssid)` from `secrets.h` so it never scans; no router after 10 s → AP only on the same channel (Lab 4 state machine). Lock the router to one channel (e.g. 6). Member 2's `web_server.cpp` only calls `wifi_link_init()`, so keep that signature stable.
9. **T06: `espnow_link.cpp`** – peer = receiver MAC on the locked channel, PMK/LMK encryption, retry up to 3 times on send failure.
10. **Downlink on the node** – the headers have no receive path yet. Add an ESP-NOW receive callback that handles `node_cmd_t` (`set_config`, `silence_alarm`, `start_ota`, `ping`) and replies with an ack (`msg_type` 2, `seq` = `cmd_seq`).
11. **T06: receiver `main.cpp`** – fill in the real MACs, allow-list, add RSSI, write one JSON line per packet at 115200 baud; read command lines from serial, pack `node_cmd_t`, send to the node MAC. No logic of its own.
12. **T14: first OTA test on one node** – download from a CoreIOT OTA package with the node's own token, write the inactive partition, reboot, confirm only after the first successful ESP-NOW send, otherwise roll back. This is the biggest risk (2.0 points); test it early.
13. **End to end with Member 2:** node → receiver → gateway → dashboard.
14. **Start the 24-hour run** on a real fridge and freezer (or a cooler box) on the evening of 4 December. It is report evidence and T09 training data.

### 3. 6–7 December – threshold sync, door alarm, OTA via gateway (week 14)
15. **T12: threshold sync branch** – when client attribute `temp_max_req` arrives, check −30 to 15 °C and save it as shared `temp_max`, so CoreIOT pushes it down to the node and the panel.
16. **T12: `DoorOpen` alarm** – `door_open` against `door_max_s`, same pattern as the temperature branch.
17. **T12: `AnomalyDetected`** warning alarm when `ai_event` arrives from the gateway.
18. **T12: inactivity alarm** when the gateway sends `disconnect` / the device goes silent (needed for TC9).
19. **T14: OTA through the gateway relay** – assign the OTA package to the `cold-unit` profile; CoreIOT sends firmware info as shared attributes, the gateway relays `start_ota`, the node reports `fw_state` and new `fw_build`. Agree the exact attributes with Member 2.
20. **FR12: local LED/buzzer** when the node's own `temp_max` is exceeded, also with the gateway offline; `silence_alarm` turns it off.
21. **Node-side config report (`msg_type` 3)** after `set_config` or a PIN change from the web page, so the threshold is the same on node, panel and CoreIOT.

### 4. 8–9 December – tests and demo clips (week 15)
22. **TC2** – 500 packets at 1, 5, 10 m and through a fridge door; delivery rate and RSSI; check I2C cable length (< 1 m). Pass: ≥ 95 % at 10 m.
23. **TC3** – high-temperature alarm; measure seconds from breach to notification (demo delay 15 s).
24. **TC4** – door-open alarm raised and cleared (demo delay 20 s).
25. **TC8** – push firmware build 4 from CoreIOT; node reports new `fw_build` and still sends data; measure update time.
26. **TC9** – unplug a node; inactivity alarm after 90 s.
27. Record demo clips for every element (T06–T14, N06) and edit the video.

### 5. 10 December – report and hand-in (week 16)
28. Report chapter 2 (analysis, technology mapping table) and chapter 5.
29. Own parts of chapters 3–4 (firmware, RuleChain, alerts, OTA, test results above).
30. Self-assessment table.
31. Note AI-tool use as you go; the report must state its extent.

## Things to agree with Member 2

- **Serial JSON for ack, config report and door event.** Section 6 only defines the telemetry line and the command line. Agree on e.g. `{"node_id":1,"type":"ack","seq":77}` and `{"node_id":1,"type":"config_report","temp_max":4.0,...}` before either side codes it.
- **Getters for the T07 web page.** `sensor.h` only exposes `sensor_init()`/`sensor_tick()`. Member 2 needs current temperature, humidity, door state and `temp_max`, plus a way to set `temp_max` and send a config report.
- **OTA notice format** from CoreIOT, so the gateway knows when to relay `start_ota`.

## Small things in the repo

- `secrets.h.example` has no ESP-NOW PMK/LMK and the receiver has no secrets file; add both (gitignored copies).
- `main.cpp` `loop()` only calls `sensor_tick()`; the telemetry send, command handling and OTA confirm need a place there.
- Work on your own branches with pull requests that Member 2 reviews (spec: commits from both members, mutual review).
