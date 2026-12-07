# OTA firmware update (T14, 2.0 points)

Member A. OTA is the riskiest element in the plan, so run the stand-alone test (step 2) first, before the gateway relay is ready.

## How it works

```text
CoreIOT OTA package ──assign──> fridge-1 (shared attrs fw_title, fw_version, fw_size, fw_checksum…)
        │                                   │ pushed via v1/gateway/attributes
        │                                   ▼
        │                          gateway: fw_version != node fw_build → {"cmd":"start_ota"}
        │                                   │ USB serial → receiver → ESP-NOW
        ▼                                   ▼
  HTTP GET /api/v1/<node token>/firmware ◄── node (over the router, same channel)
        node: check size + SHA-256 → write inactive slot → reboot → first ESP-NOW ack → confirmed
```

- **Image identity:** `FW_TITLE` is `cold-unit-node`, and `FW_BUILD` is a number in `firmware/node/include/version.h`. The package **title must be `cold-unit-node`** and its **version must be the build number** as text (`2`, `3`, …).
- **Partitions:** `default_8MB.csv` has two 3.3 MB slots (YoloUNO N8, 8 MB flash). The node always writes the one it is not running from.
- **No downgrade:** a package version lower than the running build is refused (`fw_error`), and the same build is reported as UPDATED without downloading.
- **HTTPS (optional):** with `COREIOT_HTTP_BASE "https://app.coreiot.io"` and `COREIOT_ROOT_CA` defined, the node syncs its clock over NTP and checks the server certificate. Without `COREIOT_ROOT_CA`, https is encrypted but not authenticated; plain http is the simplest for the lab.
- **Progress:** the node posts `fw_state` as telemetry straight to its own device: DOWNLOADING → DOWNLOADED → VERIFIED → UPDATING, then UPDATED or FAILED with `fw_error`. It also posts `current_fw_title` and `current_fw_version` after every boot. This is the format the CoreIOT OTA widgets read.
- **Confirmation and rollback:** the new image is on trial until its first ESP-NOW message gets a MAC ACK from the receiver. At boot the node prints `rollback: bootloader` or `rollback: software`.
  - **Bootloader mode:** the image starts as PENDING_VERIFY, and a reset before confirmation rolls it back.
  - **Software mode:** with no confirmation within 120 s, or after 3 unconfirmed boots, the node switches back to the previous slot.
  - **Either mode:** the old image then reports `fw_state: FAILED`, with the reason in `fw_error`.

## 1. Prepare

1. Fill in `secrets.h` for the fridge node. `COREIOT_TOKEN` is **fridge-1's own access token**, not the gateway token: Entities → Devices → fridge-1 → Copy access token. The router must be locked to `WIFI_CHANNEL`.
2. Flash build 1 by USB: `cd firmware/node && pio run -e node -t upload && pio device monitor`.
3. Check the boot log: `[ota] build 1 … rollback: …` and `[wifi] STA up`. Write down which rollback mode is printed. It answers the spec's open question, and the report needs it.
4. Build the update: `pio run -e node_ota_v2` creates `.pio/build/node_ota_v2/firmware.bin` (build 2).

## 2. Stand-alone test (no gateway needed)

1. CoreIOT → **Advanced features → OTA updates → +**:
   - Title `cold-unit-node`, version `2`, device profile `cold-unit`, type **Firmware**.
   - Upload `firmware.bin`.
   - Checksum: **auto-generate, SHA-256**. MD5 also works; nothing else does.
2. Assign it to **one device only** first: Devices → fridge-1 → Details → **Firmware** → select `cold-unit-node (2)` → Save.
3. In the node's serial monitor, type `ota` and press Enter.
4. Expected log:

   ```text
   [ota] start
   [ota] fw_state DOWNLOADING
   [ota] fw_state DOWNLOADED
   [ota] fw_state VERIFIED
   [ota] fw_state UPDATING
   [ota] 1034528 bytes in 14210 ms, rebooting into build 2
   [boot] cold storage node, build 2
   [ota] build 2 … ON TRIAL until first ESP-NOW success
   [ota] build 2 confirmed by the first ESP-NOW delivery
   ```

   The receiver must be powered, or the trial fails and the node rolls back, which is correct behaviour.
5. On fridge-1, **Latest telemetry** should show `fw_state = UPDATED` and `current_fw_version = 2`. Record the duration for TC8.

## 3. Through the gateway (the graded path)

1. Agree the contract with Member B: when `v1/gateway/attributes` delivers `fw_version` for a node and it differs from the `fw_build` in that node's telemetry, the gateway sends `{"node_id":1,"cmd":"start_ota","cmd_seq":N}`. The node acks, then downloads.
2. Assign the package to the **device profile** `cold-unit` (Profiles → cold-unit → Firmware). Both nodes then update.
3. Film it: CoreIOT OTA page → package assigned → serial log → `fw_build` changes on the dashboard.

## 4. Rollback demo (optional, strong evidence)

1. Build `pio run -e node_ota_rollback`, which gives build 3 with ESP-NOW disabled on purpose.
2. Upload it as version `3` and start the update as above.
3. The node boots build 3, gets no ESP-NOW delivery, and rolls back to build 2 after 120 s (bootloader mode: on the next reset).
4. CoreIOT shows `fw_state = FAILED` and `fw_error = no ESP-NOW link within 120 s after the update`.

## Troubleshooting

| Symptom | Cause / fix |
| --- | --- |
| `router not reachable` | STA not connected: wrong SSID or password, router not on `WIFI_CHANNEL`, or out of range |
| `cannot read firmware info` / HTTP 401 | Wrong `COREIOT_TOKEN` (gateway token used instead of fridge-1's) |
| HTTP -1 or refused | Try `COREIOT_HTTP_BASE "https://app.coreiot.io"` |
| `no OTA package assigned to this device` | Package not assigned to this device or its profile |
| `package title is not cold-unit-node` | Title typo in the package |
| `firmware does not fit the OTA partition` | Image larger than the slot; check `board_build.partitions = default_8MB.csv` |
| `package is older than the running build` | Raise the package version above the running `FW_BUILD` |
| `no valid clock (NTP)` | With `COREIOT_ROOT_CA` the node needs internet time; check that the router reaches pool.ntp.org |
| `checksum algorithm must be SHA256 or MD5` | Re-create the package with SHA-256 |
| Rolled back right after the update | Receiver off, wrong `RECEIVER_MAC`, or a broken image; read `fw_error` |
