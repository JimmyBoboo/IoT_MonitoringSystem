#include "local_alarm.h"

#include <Arduino.h>

#include "config.h"

namespace {

AlarmState state = {false, false, false, false, false};
uint32_t temp_since_ms = 0;  // 0 = not over threshold
uint32_t door_since_ms = 0;  // 0 = door closed

void set_outputs(bool led, bool buzzer) {
    digitalWrite(PIN_LED, led ? HIGH : LOW);
#if PIN_BUZZER >= 0
    digitalWrite(PIN_BUZZER, buzzer ? HIGH : LOW);
#else
    (void)buzzer;
#endif
}

}  // namespace

void local_alarm_evaluate(const AlarmInputs& in, uint32_t* temp_since, uint32_t* door_since,
                          AlarmState* s) {
    const uint32_t stamp = in.now_ms == 0 ? 1 : in.now_ms;

    s->temp_over = in.sensor_ok && in.temperature_c > in.temp_max_c;
    if (s->temp_over) {
        if (*temp_since == 0) {
            *temp_since = stamp;
        }
    } else {
        *temp_since = 0;
    }
    s->temp_alarm = s->temp_over && (in.now_ms - *temp_since) >= in.temp_delay_s * 1000UL;

    if (in.door_open) {
        if (*door_since == 0) {
            *door_since = stamp;
        }
    } else {
        *door_since = 0;
    }
    s->door_alarm = in.door_open && (in.now_ms - *door_since) >= in.door_max_s * 1000UL;

    s->active = s->temp_alarm || s->door_alarm;
    if (!s->active) {
        s->silenced = false;  // re-arm for the next event
    }
}

void local_alarm_init() {
    pinMode(PIN_LED, OUTPUT);
#if PIN_BUZZER >= 0
    pinMode(PIN_BUZZER, OUTPUT);
#endif
    set_outputs(false, false);
}

const AlarmState& local_alarm_tick(const AlarmInputs& in) {
    const bool was_active = state.active;
    local_alarm_evaluate(in, &temp_since_ms, &door_since_ms, &state);
    if (state.active != was_active) {
        Serial.printf("[alarm] local alarm %s (temp %d, door %d)\n", state.active ? "ON" : "off",
                      state.temp_alarm, state.door_alarm);
    }

    if (!state.active) {
        // Short heartbeat blink every 5 s so a working node is visible.
        set_outputs((in.now_ms % 5000) < 30, false);
    } else if (state.silenced) {
        set_outputs(true, false);  // steady LED: alarm acknowledged
    } else {
        const bool on = (in.now_ms % 500) < 250;  // 2 Hz
        set_outputs(on, on);
    }
    return state;
}

const AlarmState& local_alarm_state() {
    return state;
}

void local_alarm_silence() {
    if (state.active) {
        state.silenced = true;
        Serial.println("[alarm] silenced");
    }
}
