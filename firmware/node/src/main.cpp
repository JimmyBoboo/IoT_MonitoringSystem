#include <Arduino.h>

#include "espnow_link.h"
#include "ota_update.h"
#include "sensor.h"
#include "web_server.h"
#include "wifi_link.h"

// Call order matches Tech Spec v2 section 7.1. Bodies are still empty.

void setup() {
    sensor_init();
    espnow_link_init();
    wifi_link_init();
    web_server_start();
    ota_update_init();
}

void loop() {
    sensor_tick();
}
