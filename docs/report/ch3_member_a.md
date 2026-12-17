# CHAPTER 3. SYSTEM IMPLEMENTATION: Member A sections

> Draft by Member A, 6 December 2026. Sections follow the template numbering; Member B writes 3.2.2, 3.4, 3.5, 3.6.1, 3.7.
> `[Figure]` and `[Screenshot]` mark evidence still to capture on the boards and CoreIOT.

## 3.1. Hardware and Wiring Diagrams

`[Figure 3.1. Wiring of one sensor node]`

| Signal | YoloUNO pin | Part |
| --- | --- | --- |
| I2C SDA / SCL | GPIO 11 / GPIO 12 (red I2C port, as in Lab 3) | SHT30, address 0x44 (ADDR to GND) |
| Door | GPIO 6, internal pull-up | Reed switch to GND (closed = magnet near = door closed) |
| Local alarm | GPIO 48 (on-board LED); optional active buzzer on a free GPIO | FR12 |
| Silence / test | GPIO 0 (BOOT button) | short press: silence; hold 3 s: TC2 burst |
| Power | USB-C, 5 V adapter | — |

The receiver uses no pins; it is plugged into the gateway PC by USB. The board sits outside the cold unit and only the sensor cable (under 1 m) goes inside through the door seal.

`[Photo 3.2. Node mounted on the fridge, magnet on the door]`

## 3.2. Device Firmware

### 3.2.1. Sensor node (T06, T14, F01, F12)

The firmware is a PlatformIO project (Arduino framework) in `firmware/node`. It runs as one cooperative loop that never blocks for long, so ESP-NOW, the web page and the sensors are served every few milliseconds.

| Module | Responsibility |
| --- | --- |
| `sht30.cpp` | Non-blocking SHT30 driver: single-shot trigger, collect 20 ms later, CRC-8 check on temperature and humidity, soft reset and status check at start |
| `sensor.cpp` | Read every 5 s; `sensor_ok` false after 3 failures; reed switch interrupt + 50 ms debounce |
| `local_alarm.cpp` | FR12 rule (over `temp_max` for `temp_delay_s`, or door open longer than `door_max_s`); LED blink / buzzer; silence |
| `node_config.cpp` | Thresholds in flash (Preferences); range checks; partial updates |
| `wifi_link.cpp` | AP+STA on the locked channel; join without scanning; AP-only fallback; wrong-channel guard |
| `espnow_link.cpp` | Encrypted peer, send with up to 3 retries, command queue |
| `node_app.cpp` | Reporting schedule, door events, commands and acks, config reports, BOOT button, serial console |
| `ota_update.cpp`, `coreiot_http.cpp` | OTA download, checksum, trial boot, rollback, `fw_state` reports |
| `node_api.h` | Thread-safe snapshot and threshold request for the web page (Member B) |

**Start-up order.** OTA bookkeeping runs first, so a crashing new image is counted. Then thresholds, sensors and outputs. WiFi starts **before** ESP-NOW, because `esp_now_init()` needs a running radio and the channel must be locked before the receiver peer is added. The web server starts last.

**Reporting.** Telemetry goes out every 30 s. While the temperature is above `temp_max`, the door is open, or the local alarm is on, it goes out every 5 s. The first sample after a change is sent at once, so RuleChain sees a breach within seconds of its delay window ending. A door change produces a door event (message type 1) about 60 ms after the switch moves.

**Commands.** Commands arrive in an ESP-NOW callback and are queued for the main loop:

- `set_config`: fields marked "unchanged" keep their value, and out-of-range values are refused without an ack.
- `silence_alarm`
- `start_ota`: acked first, then the download starts.
- `ping`

Every command is acked with message type 2 and `seq` equal to the command's `cmd_seq`; a refused one (out of range, unknown) carries status bit 7, shown as `"ok":false`, so the gateway does not wait for a timeout. A repeated `cmd_seq` is acked again with the same result but not run twice.

**Local threshold changes.** A change from the web page is applied at once, stored as *pending* in flash (it survives a reboot) and reported every 5 s for a minute, then every 30 s, until CoreIOT answers with `set_config`. One lost frame or a gateway restart therefore cannot lose the change.

`[Listing 3.1. node_app.cpp, handle_command()]`

**Local alarm (F12).** The same delay rule as in CoreIOT runs on the node, so a unit still alarms when the gateway or the internet is down. The LED blinks at 2 Hz (and the buzzer beeps) until the condition clears or someone silences it; silenced, the LED stays on. A short heartbeat blink every 5 s shows that the node is alive.

**Serial console.** `status`, `mac`, `send`, `silence`, `tmax <C>`, `burst [n] [ms]`, `ota` and `reboot` make bring-up and testing possible without the gateway.

`[Screenshot 3.3. Node serial log at boot: build, rollback mode, WiFi, ESP-NOW peer]`

### 3.2.3. Receiver

`firmware/receiver` turns radio frames into JSON lines and JSON lines into radio frames, and makes no decisions of its own, so a Raspberry Pi with a radio could replace it later. It:

- adds both node MACs as encrypted peers and rejects any other sender;
- checks that the `node_id` in a frame matches the MAC it came from;
- adds RSSI (from the receive callback on ESP-IDF 5, or a management-frame sniffer on ESP-IDF 4.4);
- prints one line per frame;
- parses command lines from the gateway and reports `cmd_status` (`delivered`, `attempts`);
- prints statistics every minute.

The line formatter and command parser are kept free of Arduino calls (`receiver_format.cpp`) so they could be unit-tested on a PC.

`[Screenshot 3.4. Receiver output: boot line, telemetry, ack, cmd_status]`

## 3.3. Device-to-Device Communication (T06)

**Frame formats.** See Section 2.3.2 and `docs/message-format.md`. Uplink is 20 bytes and downlink 12 bytes; both are packed and checked with `static_assert`, and one header is shared by the two projects.

**Encryption.** All boards call `esp_now_set_pmk()` with the same 128-bit key, and each node has its own 128-bit LMK, which the receiver holds per peer (`encrypt = true`). Keys are random 32-character hex strings in `secrets.h`, which is not committed. Both ends also check the destination MAC, so a frame unicast to another board is dropped.

**Retries.** `espnow_link_send()` sends, waits up to 100 ms for the MAC-layer result, and retries up to 3 times with a 15–35 ms back-off. The send-status counters (`ok`, `failed`, `retries`) are shown by `status` and on the web page.

**Channel lock.** All three boards and the router use channel 9. `WiFi.begin(ssid, pass, WIFI_CHANNEL, bssid)` joins without a full scan. A 10 s connection timeout switches the node to AP-only mode and re-locks the channel (Lab 4 state machine), with a retry every 5 minutes.

`[Table 3.x. TC2 results, from Chapter 4]`

## 3.6. CoreIOT Platform

### 3.6.2. RuleChain (T12) and Notification Alerts (T13)

The rule chain "Cold Unit" (27 nodes) is the default rule chain of the profile `cold-unit` (Figure 3.x). Its script nodes are written in TBEL; JavaScript versions are kept as a fallback.

`[Screenshot 3.5. Rule chain editor with the Cold Unit chain]`

| Branch | Nodes | Logic |
| --- | --- | --- |
| Save | Message type switch → save telemetry / client attributes | Normal storage, since this chain replaces Root for the profile |
| Guard | inside both switches | Readings with `backfill:true` (replayed buffer) and readings older than the running breach are ignored, so an outage replay cannot raise a false alarm |
| Temperature | Get thresholds → Evaluate temperature (switch) → set/reset `breach_since`, create/clear `HighTemperature` | Alarm when the breach has lasted `temp_delay_s`; cleared when the value is back under the limit |
| Door | Evaluate door → set/reset `door_since`, create/clear `DoorOpen` | Same pattern with `door_max_s` |
| AI | Evaluate AI result → create/clear `AnomalyDetected` | Driven by the gateway's `ai_event` / `anomaly_score` |
| Offline | `node_online` false/true from the gateway, and Inactivity / Activity event as backup → create/clear `NodeOffline` | gateway liveness 90 s; `inactivityTimeout` = 90 000 ms |
| Sync | `temp_max_req` in range? → transform → save shared `temp_max` (notify device, every time) | One source of truth; the push confirms the node's pending change; no loop because the node never reports in answer to `set_config` |
| Notify | Created → "raised" text, Cleared → "cleared" text → REST API Call | Telegram `sendMessage` |

`[Listing 3.2. temp_switch.tbel, from coreiot/rulechain/rule_scripts.txt]`

`[Screenshot 3.6. Telegram messages for HighTemperature raised and cleared]`

The scripts and the wiring were tested offline before importing them: `test_rulechain.js` walks the exported graph and runs the scripts for every scenario (128 checks). Section 4.2 has the measured delays on CoreIOT.

### 3.6.3. OTA Firmware Update (T14)

`[Figure 3.7. OTA sequence: package → shared attributes → gateway → start_ota → HTTP download → trial → confirm]`

1. The package (title `cold-unit-node`, version = build number, SHA-256 checksum) is uploaded and assigned to the profile.
2. CoreIOT updates the `fw_*` shared attributes, and the gateway relays `start_ota` to the node whose `fw_build` differs.
3. The node acks, joins the router if needed, reads `fw_title`, `fw_version`, `fw_size`, `fw_checksum` with its own token, and streams `/api/v1/<token>/firmware` into the inactive slot while hashing it.
4. Size and checksum are verified before the slot is activated. The node writes the trial state to flash and restarts.
5. The new build is confirmed by its first acknowledged ESP-NOW frame, and the node reports `fw_state = UPDATED` and `current_fw_version`.
6. Without that confirmation, the node goes back to the previous image: by the bootloader if rollback is compiled in, otherwise by the software fallback after 120 s or 3 boots. The old image then reports `FAILED` with the reason.

`[Screenshot 3.8. CoreIOT OTA package and device fw_state history]` `[Serial log 3.9. Update from build 1 to 2]` `[Serial log 3.10. Rollback demo with build 3]`
