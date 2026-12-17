# Technology element self-assessment table (draft)

> Member A, 6 December 2026. The lecturer grades from this table: an element without evidence earns no points [1]. Fill in "Evidence" with video timestamps and figure numbers once the video and report exist. Mark "Yes" only for elements the video shows working.

*Table A. Technology elements (maximum 8 points)*

| ID | Technology element | Pts | Done? | Report section | Evidence | Owner |
| --- | --- | --- | --- | --- | --- | --- |
| T01 | Sensor using I2C on Tasmota | 0.5 | No | — | — | — |
| T02 | Sensor using Modbus RS485 | 1.0 | No | — | — | — |
| T03 | Sensor via BLE | 1.5 | No | — | — | — |
| T04 | TinyML on the device | 1.0 | No | — | — | — |
| T05 | TinyML tooling | 1.0 | No | — | — | — |
| T06 | ESP-NOW | 1.5 | Yes | 2.3.2, 3.3, 4.2 (TC2) | video mm:ss; Table 4.2; receiver log | A |
| T07 | On-device web server | 1.0 | Yes | 3.2.2, 4.2 (TC7) | video mm:ss; phone screenshot | B |
| T08 | IoT Gateway on a PC | 1.0 | Yes | 2.3.3, 3.4 (TC1, TC5) | video mm:ss; gateway log; sub-devices on CoreIOT | B |
| T09 | AI on the gateway | 1.0 | Yes | 2.3.4, 3.5, 4.2 (TC10) | video mm:ss; train_anomaly --evaluate output; AI score chart | B |
| T10 | Gateway monitoring and control interface | 1.0 | Yes | 3.4 (TC6) | video mm:ss; panel offline | B |
| T11 | Templates and dashboards | 1.0 | Yes | 3.6.1 | dashboard link; screenshot | B |
| T12 | RuleChain smart features | 1.0 | Yes | 2.3.5, 3.6.2 (TC3, TC4, TC9, sync) | rule chain screenshot; video mm:ss | A |
| T13 | Alert notifications on threshold | 0.5 | Yes | 3.6.2 (TC3, TC4) | Telegram screenshots; video mm:ss | A |
| T14 | OTA firmware update | 2.0 | No (TC8 failed: node crashes after the download and keeps the old build) | 3.6.3, 4.2 (TC8) | — | A |
| T15 | IoT Gateway on CoreIOT synced with local gateway | 2.0 | No (not claimed) | — | — | — |

*Table B. Advanced features (maximum 1 point)*

| ID | Advanced feature | Pts | Done? | Report section | Evidence | Owner |
| --- | --- | --- | --- | --- | --- | --- |
| N06 | Custom dashboard that detects and records events | 1.0 | Yes | 3.7 | event page screenshot; CSV | B |
| other N0x | — | — | No | — | — | — |

**Total self-assessed score:** Technology: 8.0 claimed → **8**/8 (Member A 3.0, Member B 5.0) – Advanced: **1**/1

T14 is not claimed because OTA did not work in TC8. The total is exactly 8.0, so every claimed element needs clear evidence in the video. If one 1.0-point element is not accepted, the total is 7.0.

---

# Task assignment table (draft)

| No. | Full name | Student ID | Assigned tasks | Share |
| --- | --- | --- | --- | --- |
| 1 | [Member A] | [ID] | Node firmware: sensors, local alarm, ESP-NOW + encryption, WiFi channel lock (T06); receiver; RuleChain + threshold sync (T12); Telegram alerts (T13); OTA (T14); TC2, TC3, TC4, TC8, TC9, 24-hour run; report chapters 2 and 5, own parts of 3–4, self-assessment table; video recording and editing | 50 % |
| 2 | [Member B] | [ID] | Node web server (T07); gateway: serial reader, Gateway API, command router, buffer (T08); local panel (T10); anomaly detection (T09); device profile and dashboards (T11); event page (N06); TC1, TC5, TC6, TC7, TC10; report chapters 1 and 6, own parts of 3–4, README, this table; video script and narration | 50 % |
