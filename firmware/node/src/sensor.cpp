#include "sensor.h"

#include <Arduino.h>
#include <Wire.h>

#include "config.h"
#include "sht30.h"

namespace {

Sht30 sht;
bool sht_present = false;
bool measuring = false;
uint32_t trigger_ms = 0;
uint32_t next_read_ms = 0;
uint8_t fail_count = SENSOR_FAILS_BEFORE_NOT_OK;  // not ok until the first good read
bool have_reading = false;
float last_temp_c = 0.0f;
float last_hum_pct = 0.0f;

volatile bool door_irq = false;
volatile uint32_t door_irq_ms = 0;
bool door_open_state = false;
bool door_event = false;
uint32_t door_candidate_since = 0;
bool door_candidate = false;

constexpr uint32_t SHT30_CONVERSION_MS = 20;

bool read_door_pin() {
    const bool level_low = digitalRead(PIN_REED) == LOW;
#if REED_OPEN_WHEN_LOW
    return level_low;
#else
    return !level_low;
#endif
}

void IRAM_ATTR on_reed_change() {
    door_irq = true;
    door_irq_ms = millis();
}

void note_failure() {
    if (fail_count < SENSOR_FAILS_BEFORE_NOT_OK) {
        fail_count++;
    }
}

void tick_sht(uint32_t now) {
    if (!sht_present) {
        // Retry detection every read period, so a sensor plugged in later is found.
        if (static_cast<int32_t>(now - next_read_ms) >= 0) {
            next_read_ms = now + SENSOR_READ_PERIOD_MS;
            sht_present = sht.begin();
            if (sht_present) {
                next_read_ms = now;  // measure at once after the sensor is back
            } else {
                note_failure();
            }
        }
        return;
    }
    if (!measuring) {
        if (static_cast<int32_t>(now - next_read_ms) >= 0) {
            next_read_ms = now + SENSOR_READ_PERIOD_MS;
            if (sht.trigger()) {
                measuring = true;
                trigger_ms = now;
            } else {
                note_failure();
                sht_present = false;
            }
        }
        return;
    }
    if (now - trigger_ms < SHT30_CONVERSION_MS) {
        return;
    }
    measuring = false;
    if (sht.collect()) {
        last_temp_c = sht.temperature_c();
        last_hum_pct = sht.humidity_pct();
        have_reading = true;
        fail_count = 0;
    } else {
        note_failure();
    }
}

void tick_door(uint32_t now) {
    // The interrupt only wakes the debounce early; polling every loop is the fallback.
    if (door_irq) {
        door_irq = false;
        door_candidate_since = door_irq_ms;
    }
    const bool raw = read_door_pin();
    if (raw != door_candidate) {
        door_candidate = raw;
        door_candidate_since = now;
    }
    if (door_candidate != door_open_state && now - door_candidate_since >= DOOR_DEBOUNCE_MS) {
        door_open_state = door_candidate;
        door_event = true;
    }
}

}  // namespace

void sensor_init() {
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    sht_present = sht.begin();
    next_read_ms = millis();

    pinMode(PIN_REED, INPUT_PULLUP);
    door_open_state = read_door_pin();
    door_candidate = door_open_state;
    door_candidate_since = millis();
    attachInterrupt(digitalPinToInterrupt(PIN_REED), on_reed_change, CHANGE);

    Serial.printf("[sensor] SHT30 %s, door %s\n", sht_present ? "found" : "NOT found",
                  door_open_state ? "open" : "closed");
}

void sensor_tick() {
    const uint32_t now = millis();
    tick_sht(now);
    tick_door(now);
}

bool sensor_has_reading() {
    return have_reading;
}

bool sensor_ok() {
    return have_reading && fail_count < SENSOR_FAILS_BEFORE_NOT_OK;
}

float sensor_temperature_c() {
    return last_temp_c;
}

float sensor_humidity_pct() {
    return last_hum_pct;
}

bool sensor_door_open() {
    return door_open_state;
}

bool sensor_take_door_event() {
    const bool e = door_event;
    door_event = false;
    return e;
}
