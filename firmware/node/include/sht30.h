#pragma once

#include <stdint.h>

// Minimal non-blocking SHT30 driver. Member A, FR1.
// Single shot, high repeatability, no clock stretching, split into trigger and collect
// so the main loop never waits the 15 ms conversion time.
// Datasheet: Sensirion SHT3x-DIS, I2C address 0x44 (ADDR pin low), CRC-8 poly 0x31.

class Sht30 {
public:
    bool begin();               // soft reset, then checks the status register
    bool trigger();             // start one measurement
    bool collect();             // read result (call >= 15 ms after trigger)
    float temperature_c() const { return temperature_c_; }
    float humidity_pct() const { return humidity_pct_; }

    // Pure helpers, exposed for host unit tests.
    static uint8_t crc8(const uint8_t* data, uint8_t len);
    static bool decode(const uint8_t raw[6], float* temperature_c, float* humidity_pct);

private:
    bool command(uint16_t cmd);
    float temperature_c_ = 0.0f;
    float humidity_pct_ = 0.0f;
};
