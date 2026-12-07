#include "dht20.h"

#include <Arduino.h>
#include <Wire.h>

#include "config.h"

uint8_t Dht20::crc8(const uint8_t* data, uint8_t len) {
    uint8_t crc = 0xFF;
    for (uint8_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint8_t bit = 0; bit < 8; bit++) {
            crc = (crc & 0x80) ? static_cast<uint8_t>((crc << 1) ^ 0x31) : static_cast<uint8_t>(crc << 1);
        }
    }
    return crc;
}

bool Dht20::decode(const uint8_t raw[7], float* temperature_c, float* humidity_pct) {
    if (raw[0] & 0x80) {
        return false;  // still busy
    }
    if (crc8(raw, 6) != raw[6]) {
        return false;
    }
    const uint32_t hum_raw = (static_cast<uint32_t>(raw[1]) << 12) |
                             (static_cast<uint32_t>(raw[2]) << 4) |
                             (static_cast<uint32_t>(raw[3]) >> 4);
    const uint32_t temp_raw = ((static_cast<uint32_t>(raw[3]) & 0x0F) << 16) |
                              (static_cast<uint32_t>(raw[4]) << 8) |
                              static_cast<uint32_t>(raw[5]);
    *humidity_pct = static_cast<float>(hum_raw) * 100.0f / 1048576.0f;
    *temperature_c = static_cast<float>(temp_raw) * 200.0f / 1048576.0f - 50.0f;
    return true;
}

uint8_t Dht20::read_status() {
    Wire.beginTransmission(DHT20_I2C_ADDR);
    Wire.write(0x71);
    if (Wire.endTransmission() != 0) {
        return 0xFF;
    }
    if (Wire.requestFrom(static_cast<int>(DHT20_I2C_ADDR), 1) != 1) {
        return 0xFF;
    }
    return static_cast<uint8_t>(Wire.read());
}

// Register initialisation from the Aosong sample code, needed when status & 0x18 != 0x18.
bool Dht20::reset_register(uint8_t reg) {
    uint8_t value[3] = {0, 0, 0};
    Wire.beginTransmission(DHT20_I2C_ADDR);
    Wire.write(reg);
    Wire.write(0x00);
    Wire.write(0x00);
    if (Wire.endTransmission() != 0) {
        return false;
    }
    delay(5);
    if (Wire.requestFrom(static_cast<int>(DHT20_I2C_ADDR), 3) != 3) {
        return false;
    }
    for (uint8_t i = 0; i < 3; i++) {
        value[i] = static_cast<uint8_t>(Wire.read());
    }
    delay(10);
    Wire.beginTransmission(DHT20_I2C_ADDR);
    Wire.write(static_cast<uint8_t>(0xB0 | reg));
    Wire.write(value[1]);
    Wire.write(value[2]);
    return Wire.endTransmission() == 0;
}

bool Dht20::begin() {
    delay(100);  // power-on time
    const uint8_t status = read_status();
    if (status == 0xFF) {
        return false;  // nothing answers at 0x38
    }
    if ((status & 0x18) != 0x18) {
        reset_register(0x1B);
        reset_register(0x1C);
        reset_register(0x1E);
        delay(10);
    }
    return true;
}

bool Dht20::trigger() {
    Wire.beginTransmission(DHT20_I2C_ADDR);
    Wire.write(0xAC);
    Wire.write(0x33);
    Wire.write(0x00);
    return Wire.endTransmission() == 0;
}

bool Dht20::collect() {
    uint8_t raw[7];
    if (Wire.requestFrom(static_cast<int>(DHT20_I2C_ADDR), 7) != 7) {
        return false;
    }
    for (uint8_t i = 0; i < 7; i++) {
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
