# Demo video shot list (5–10 minutes)

Member A records and edits; Member B writes the script and narrates. One clip per graded element, each showing the action and its effect on screen at the same time. Note each clip's start time (mm:ss) for the self-assessment table.

**Recording tips**
- Use a phone on a stand for the hardware and screen recording (OBS or Xbox Game Bar) for the PC.
- Put the serial monitor, the dashboard and the Telegram window side by side on one screen.
- Keep a wall clock or the OS clock visible so latencies can be read off the video.
- Use the demo delays (15 s and 20 s) and cut out the waiting with a visible "+15 s" caption.

| # | Element | Shot | Length |
| --- | --- | --- | --- |
| 1 | Intro | Fridge, freezer, boards outside, cables through the seal; architecture figure | 0:30 |
| 2 | T06 | Receiver log: telemetry lines from both nodes with RSSI; door opened → `door_event` line at once; TC2 result row at 10 m | 0:45 |
| 3 | T08, T11 | Gateway console → dashboard updating; the two sub-devices under the gateway on CoreIOT (B) | 0:40 |
| 4 | T12 + T13 temperature | Sensor warmed → dashboard over 5 °C → +15 s → Telegram "ALARM HighTemperature … above the limit for 15 s" → cooled → "CLEARED" | 1:00 |
| 5 | T12 + T13 door | Door open → +20 s → Telegram DoorOpen → close → CLEARED | 0:40 |
| 6 | F12 local alarm | Gateway PC unplugged from the internet → node LED/buzzer still alarms → BOOT short press silences | 0:30 |
| 7 | T07 + sync | Phone on the node web page, PIN, `temp_max` 4.0 → CoreIOT shared attribute becomes 4.0 → panel shows 4.0 (B + A) | 0:45 |
| 8 | T10 | Local panel working with internet off (B) | 0:30 |
| 9 | T09, N06 | Injected fault → AnomalyDetected alarm + Telegram; event page with CSV (B) | 1:00 |
| 10 | T14 | OTA package on CoreIOT → assign → node log DOWNLOADING…UPDATED → `fw_build` 1 → 2 on the dashboard; optional: rollback demo with `fw_error` | 1:15 |
| 11 | TC9 | Node unplugged → NodeOffline alarm (cut the wait) → plugged in → CLEARED | 0:30 |
| 12 | Close | Self-assessment total, GitHub link | 0:15 |
