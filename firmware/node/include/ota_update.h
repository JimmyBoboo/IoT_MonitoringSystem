#pragma once

// T14, FR11. Member A.
// On start_ota, download firmware over HTTP from CoreIOT with this node's token,
// write the inactive OTA partition, and reboot. Confirm the new image only after
// the first successful ESP-NOW send. Otherwise roll back.
// Check that the Arduino-ESP32 bootloader on the YoloUNO has app rollback enabled.

void ota_update_init();
void ota_update_start();
