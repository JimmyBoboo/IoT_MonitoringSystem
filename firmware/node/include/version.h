#pragma once

// Firmware identity used by OTA (T14).
// FW_TITLE must equal the "Title" of the OTA package on CoreIOT.
// FW_BUILD is reported as fw_build (telemetry) and current_fw_version (string).
// To test OTA: build once with FW_BUILD 1 and flash by USB, then raise FW_BUILD,
// build again and upload .pio/build/<env>/firmware.bin as OTA package version "2".

#ifndef FW_TITLE
#define FW_TITLE "cold-unit-node"
#endif

#ifndef FW_BUILD
#define FW_BUILD 1
#endif
