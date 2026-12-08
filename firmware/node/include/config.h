#pragma once

#include <stdint.h>

// Pins and timing for the sensor node. Member A.
// Pin numbers are ESP32-S3 GPIO numbers. Check them against the YoloUNO silkscreen
// before wiring. If the YoloUNO follows the Arduino Nano ESP32 mapping (D13 = GPIO48,
// A4/A5 = GPIO11/12, which matches Labs 2 and 3), then GPIO6 = D3 and GPIO8 = D5.

#ifndef PIN_I2C_SDA
#define PIN_I2C_SDA 11  // Lab 3: Wire.begin(11, 12)
#endif
#ifndef PIN_I2C_SCL
#define PIN_I2C_SCL 12
#endif
#ifndef PIN_REED
#define PIN_REED 6  // reed switch between this pin and GND, internal pull-up
#endif
#ifndef PIN_LED
#define PIN_LED 48  // on-board LED (Lab 2)
#endif
#ifndef PIN_BUZZER
#define PIN_BUZZER -1  // active buzzer (HIGH = on). -1 = not fitted, LED only. e.g. 8
#endif
#ifndef PIN_BOOT
#define PIN_BOOT 0  // BOOT button: short press = silence local alarm, hold 3 s = TC2 burst
#endif

// A normally-open reed switch closes (pin LOW) when the magnet on the door is near,
// so LOW means the door is closed. Set to 1 for a normally-closed switch.
#ifndef REED_OPEN_WHEN_LOW
#define REED_OPEN_WHEN_LOW 0
#endif

constexpr uint8_t SHT30_I2C_ADDR = 0x44;

constexpr uint32_t SENSOR_READ_PERIOD_MS = 5000;     // SHT30 read
constexpr uint32_t TELEMETRY_PERIOD_MS = 30000;      // FR1: every 30 s
constexpr uint32_t TELEMETRY_FAST_PERIOD_MS = 5000;  // while over threshold or door open
constexpr uint32_t DOOR_DEBOUNCE_MS = 50;            // FR1
constexpr uint8_t SENSOR_FAILS_BEFORE_NOT_OK = 3;

constexpr uint8_t ESPNOW_MAX_RETRIES = 3;            // T06: retry up to 3 times
constexpr uint32_t ESPNOW_SEND_TIMEOUT_MS = 100;

constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 10000;  // Lab 4: 10 s, then AP only
constexpr uint32_t WIFI_RETRY_PERIOD_MS = 300000;    // try the router again every 5 min

constexpr uint32_t OTA_CONFIRM_TIMEOUT_MS = 120000;  // new image must reach the receiver
constexpr uint8_t OTA_MAX_UNCONFIRMED_BOOTS = 3;
constexpr uint32_t HTTP_TIMEOUT_MS = 15000;

constexpr uint32_t BOOT_LONG_PRESS_MS = 3000;
constexpr uint32_t BURST_START_DELAY_MS = 10000;     // time to walk away before TC2 starts
constexpr uint16_t BURST_DEFAULT_COUNT = 500;
constexpr uint16_t BURST_DEFAULT_INTERVAL_MS = 100;
