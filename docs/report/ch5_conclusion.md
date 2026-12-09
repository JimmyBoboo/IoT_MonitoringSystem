# CHAPTER 5. CONCLUSION AND FUTURE WORK

> Draft by Member A, 6 December 2026. Replace the "…" with measured values from Chapter 4, and keep only the claims that the demo video shows.

## 5.1. Achieved Results

The group built a cold storage monitoring system for a café or restaurant on the IoT Gateway model. Two ESP32-S3 nodes measure temperature, humidity and door state at a refrigerator and a freezer. They send the readings over encrypted ESP-NOW to a receiver, and a PC gateway forwards them to CoreIOT and sends commands back.

| Objective (Section 1.3) | Result |
| --- | --- |
| Monitor 2 cold units, reading every 30 s | Done; every 5 s while a limit is exceeded or the door is open |
| Alert within one minute after the delay window | HighTemperature … s, DoorOpen … s after the window (Table 4.3) |
| Live and historical data on CoreIOT and the local panel | … |
| One consistent threshold everywhere | Done through shared attributes and RuleChain sync, without update loops |
| Detect slow faults (AI on the gateway) | … |
| Firmware update over the air | Done with verified download, trial boot and rollback (Table 4.4) |
| Event log (bonus) | … |

Technology elements shown with evidence: T06, T07, T08, T09, T10, T11, T12, T13, T14 (planned 10.0 points, counted as 8) and N06 (bonus). *Update after the demo video is final.*

## 5.2. Limitations

- **Power.** Nodes need USB power; battery operation and sleep were left out because a sleeping node cannot serve its web page or receive commands.
- **Sensor.** The SHT30 is not sealed, so freezer humidity readings are not meaningful and frost can damage it. Temperature accuracy is about ±0.2 °C typical, without calibration or food-safety certification.
- **One channel.** ESP-NOW, the node access point and the router link share one radio channel. If the router is moved to another channel, the node's web page and OTA stop until the configuration is changed; ESP-NOW keeps working.
- **Cloud timing.** The offline alarm depends on CoreIOT's activity check interval (measured …).
- **Scale.** Two units and one receiver; the node list, MACs and keys are configured by hand at build time.
- **Tested only in the lab / one site** (… hours of continuous operation).

## 5.3. Future Work

- A sealed probe (e.g. DS18B20 or an RS485 industrial sensor, T02) for freezers; calibration against a reference thermometer.
- Battery nodes that sleep between readings and wake for a short ESP-NOW exchange, with WiFi only in a maintenance mode.
- Pairing new nodes from the dashboard instead of editing `secrets.h`; per-node keys.
- Defrost-aware rules (learn the defrost schedule and widen the window during it), using the AI layer.
- Synchronising the local gateway with an IoT Gateway device on CoreIOT (T15), and an LLM assistant that answers "what happened last night?" from the event log (N01).
