#include <Arduino.h>

#include "espnow_link.h"
#include "local_alarm.h"
#include "node_app.h"
#include "node_config.h"
#include "ota_update.h"
#include "sensor.h"
#include "version.h"
#include "web_server.h"
#include "wifi_link.h"

// Init order (Tech Spec v2, section 7.1, corrected):
//  1. OTA bookkeeping first, so a crashing new image is counted before anything else runs.
//  2. Thresholds from flash, sensors, local alarm outputs.
//  3. WiFi BEFORE ESP-NOW: esp_now_init() fails unless the radio is started, and the
//     channel must be locked before the receiver peer is added.
//  4. Web server (Member B) last; its wifi_link_init() call is a no-op by then.

// Default for Member B's hook, so the node builds before web_server.cpp is finished.
__attribute__((weak)) void web_server_tick() {}

void setup() {
    Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
    // On a USB power adapter nobody reads the CDC port; never block the loop on it.
    Serial.setTxTimeoutMs(0);
#endif
    delay(200);
    Serial.printf("\n[boot] cold storage node, build %d\n", FW_BUILD);

    ota_update_init();
    node_config_load();
    sensor_init();
    local_alarm_init();
    wifi_link_init();
    espnow_link_init();
    web_server_start();
    node_app_init();
}

void loop() {
    wifi_link_tick();
    sensor_tick();
    node_app_tick();
    ota_update_tick();
    web_server_tick();
    delay(2);
}
