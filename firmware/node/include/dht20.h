#pragma once

#include <stdint.h>

// Minimal non-blocking DHT20 (AHT20 core) driver. Member A, FR1.
// Same calls as the Lab 3 driver (begin, then read temperature and humidity), split
// into trigger and collect so the main loop never waits the 80 ms conversion time.
// Datasheet: Aosong DHT20, I2C address 0x38, command 0xAC 0x33 0x00, CRC-8 poly 0x31.

class Dht20 {
public:
    bool begin();               // checks status, initialises calibration registers
    bool trigger();             // start one measurement
    bool collect();             // read result (call >= 80 ms after trigger)
    float temperature_c() const { return temperature_c_; }
    float humidity_pct() const { return humidity_pct_; }

    // Pure helpers, exposed for host unit tests.
    static uint8_t crc8(const uint8_t* data, uint8_t len);
    static bool decode(const uint8_t raw[7], float* temperature_c, float* humidity_pct);

private:
    bool reset_register(uint8_t reg);
    uint8_t read_status();
    float temperature_c_ = 0.0f;
    float humidity_pct_ = 0.0f;
};
