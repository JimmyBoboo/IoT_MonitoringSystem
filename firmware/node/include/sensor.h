#pragma once

#include <stdint.h>

// FR1. Member A.
// SHT30 on I2C GPIO 11 (SDA) and GPIO 12 (SCL), address 0x44. Same port as Lab 3.
// Read every SENSOR_READ_PERIOD_MS without blocking the loop.
// Reed switch polled every loop with a 50 ms debounce, so a door event is sent at once.
// The threshold (temp_max) lives in node_config, the local LED/buzzer in local_alarm.

void sensor_init();
void sensor_tick();

bool sensor_has_reading();      // at least one good SHT30 reading since boot
bool sensor_ok();               // false after 3 failed reads in a row or no SHT30
float sensor_temperature_c();   // last good value
float sensor_humidity_pct();
bool sensor_door_open();        // debounced
bool sensor_take_door_event();  // true once after each debounced door change
