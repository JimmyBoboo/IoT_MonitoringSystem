#pragma once

// T14, FR11. Member A.
// Flow (see docs/coreiot/ota-guide.md):
//  1. An OTA package (title "cold-unit-node", version "<build>") is assigned to the
//     cold-unit device profile. CoreIOT sets fw_title/fw_version/... shared attributes
//     on fridge-1 and freezer-1 and pushes them to the gateway.
//  2. The gateway sees fw_version != the node's fw_build and sends start_ota (cmd 3).
//     For tests without the gateway, type "ota" in the node's serial console.
//  3. The node reads the firmware info and downloads the binary over HTTP with its own
//     device token, checks size and checksum (SHA256 or MD5), writes the inactive OTA
//     partition and reboots. fw_state (DOWNLOADING ... UPDATED / FAILED) is posted as
//     telemetry straight to CoreIOT, as the CoreIOT OTA dashboard expects.
//  4. The new image is confirmed only after its first successful ESP-NOW send.
//     If the bootloader has app rollback, the image boots as PENDING_VERIFY and an
//     unconfirmed reboot rolls back. Otherwise a software fallback does the same: no
//     ESP-NOW success within 120 s, or 3 unconfirmed boots, switches back to the old slot.

void ota_update_init();             // call first in setup()
void ota_update_tick();             // confirm deadline, pending fw_state reports
void ota_update_note_link_ok();     // after each successful ESP-NOW send
void ota_update_request();          // start_ota received: run on the next loop pass
bool ota_update_pending_request();
void ota_update_start();            // runs the download now (blocking, 10-60 s)
const char* ota_update_rollback_mode();  // "bootloader" or "software"
