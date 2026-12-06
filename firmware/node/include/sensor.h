#pragma once

#include <stdint.h>

// FR1. Member A.
// DHT20 on I2C GPIO 11 (SDA) and GPIO 12 (SCL), address 0x38. Lab 3 wiring.
// Read every SENSOR_READ_PERIOD_MS without blocking the loop.
// Reed switch on interrupt with a 50 ms debounce, so a door event is sent at once.
// The threshold (temp_max) lives in node_config, the local LED/buzzer in local_alarm.

void sensor_init();
void sensor_tick();

bool sensor_has_reading();      // at least one good DHT20 reading since boot
bool sensor_ok();               // false after 3 failed reads in a row or no DHT20
float sensor_temperature_c();   // last good value
float sensor_humidity_pct();
bool sensor_door_open();        // debounced
bool sensor_take_door_event();  // true once after each debounced door change
