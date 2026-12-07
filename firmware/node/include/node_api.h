#pragma once

#include <stdint.h>

// Read/write access for Member B's web page (T07). Member A.
// Safe to call from any FreeRTOS task: the snapshot is copied under a lock, and a
// threshold change is only queued here. The main loop applies it, stores it in flash and
// sends the config report (msg_type 3) over ESP-NOW, so the radio is never touched from
// the web server task.

struct NodeSnapshot {
    uint8_t node_id;
    bool sensor_ok;
    float temperature_c;    // valid only when sensor_ok
    float humidity_pct;     // valid only when sensor_ok
    bool door_open;
    float temp_max_c;
    uint16_t temp_delay_s;
    uint16_t door_max_s;
    bool local_alarm;       // LED/buzzer alarm active
    bool alarm_silenced;
    bool config_pending;    // local temp_max change not yet confirmed by CoreIOT
    bool wifi_sta_up;
    uint32_t uptime_s;
    uint16_t fw_build;
    uint32_t last_seq;
    uint32_t espnow_ok;
    uint32_t espnow_failed;
};

NodeSnapshot node_snapshot();

// Queue a local threshold change (web page after the PIN check).
// Returns false if the value is outside -30.0 .. 15.0 degC; nothing is queued then.
bool node_request_temp_max(float celsius);

// Queue a local alarm silence (same as the BOOT button).
void node_request_silence();
