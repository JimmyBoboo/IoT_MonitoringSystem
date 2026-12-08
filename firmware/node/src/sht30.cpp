#include "sht30.h"

#include <Arduino.h>
#include <Wire.h>

#include "config.h"

uint8_t Sht30::crc8(const uint8_t* data, uint8_t len) {
    uint8_t crc = 0xFF;
    for (uint8_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint8_t bit = 0; bit < 8; bit++) {
            crc = (crc & 0x80) ? static_cast<uint8_t>((crc << 1) ^ 0x31) : static_cast<uint8_t>(crc << 1);
        }
    }
    return crc;
}

// raw = temp msb, lsb, crc, hum msb, lsb, crc
bool Sht30::decode(const uint8_t raw[6], float* temperature_c, float* humidity_pct) {
    if (crc8(raw, 2) != raw[2] || crc8(raw + 3, 2) != raw[5]) {
        return false;
    }
    const uint16_t temp_raw = static_cast<uint16_t>((raw[0] << 8) | raw[1]);
    const uint16_t hum_raw = static_cast<uint16_t>((raw[3] << 8) | raw[4]);
    *temperature_c = -45.0f + 175.0f * static_cast<float>(temp_raw) / 65535.0f;
    *humidity_pct = 100.0f * static_cast<float>(hum_raw) / 65535.0f;
    return true;
}

bool Sht30::command(uint16_t cmd) {
    Wire.beginTransmission(SHT30_I2C_ADDR);
    Wire.write(static_cast<uint8_t>(cmd >> 8));
    Wire.write(static_cast<uint8_t>(cmd & 0xFF));
    return Wire.endTransmission() == 0;
}

bool Sht30::begin() {
    delay(2);  // power-up time is 1 ms
    if (!command(0x30A2)) {
        return false;  // nothing answers at 0x44
    }
    delay(2);
    if (!command(0xF32D) || Wire.requestFrom(static_cast<int>(SHT30_I2C_ADDR), 3) != 3) {
        return false;
    }
    uint8_t status[3];
    for (uint8_t i = 0; i < 3; i++) {
        status[i] = static_cast<uint8_t>(Wire.read());
    }
    return crc8(status, 2) == status[2];
}

bool Sht30::trigger() {
    return command(0x2400);
}

bool Sht30::collect() {
    uint8_t raw[6];
    // Without clock stretching the sensor NACKs the read until the result is ready.
    if (Wire.requestFrom(static_cast<int>(SHT30_I2C_ADDR), 6) != 6) {
        return false;
    }
    for (uint8_t i = 0; i < 6; i++) {
        raw[i] = static_cast<uint8_t>(Wire.read());
    }
    float t = 0.0f;
    float h = 0.0f;
    if (!decode(raw, &t, &h)) {
        return false;
    }
    temperature_c_ = t;
    humidity_pct_ = h;
    return true;
}
