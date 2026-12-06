#pragma once

#include <stdint.h>

// FR12. Member A. The node's own warning, independent of the gateway and CoreIOT.
// Raised when the temperature stays above temp_max for temp_delay_s, or the door stays
// open longer than door_max_s (same rule as RuleChain, evaluated locally).
// Output: on-board LED blinks (and the optional buzzer beeps). silence_alarm or a short
// BOOT press mutes it; it re-arms by itself once the condition clears.

struct AlarmInputs {
    uint32_t now_ms;
    bool sensor_ok;
    float temperature_c;
    bool door_open;
    float temp_max_c;
    uint16_t temp_delay_s;
    uint16_t door_max_s;
};

struct AlarmState {
    bool temp_over;     // temperature above temp_max right now
    bool temp_alarm;    // ... for at least temp_delay_s
    bool door_alarm;    // door open for at least door_max_s
    bool active;        // temp_alarm || door_alarm
    bool silenced;
};

void local_alarm_init();
// Evaluates the rule and drives the LED/buzzer. Call every loop.
const AlarmState& local_alarm_tick(const AlarmInputs& in);
const AlarmState& local_alarm_state();
void local_alarm_silence();

// Pure rule, no I/O. Exposed for host tests.
void local_alarm_evaluate(const AlarmInputs& in, uint32_t* temp_since_ms, uint32_t* door_since_ms,
                          AlarmState* state);
