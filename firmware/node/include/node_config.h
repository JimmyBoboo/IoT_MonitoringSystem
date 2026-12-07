#pragma once

#include <stdint.h>

// Thresholds the node uses for its own LED/buzzer (FR12) and reports in every message.
// Stored in flash (Preferences namespace "node"). Member A.
// CoreIOT shared attributes are the source of truth: the gateway pushes them down with
// set_config. A change made on the node web page is applied here and reported up as a
// config report (msg_type 3), which RuleChain turns into the shared attribute.

struct NodeConfig {
    int16_t temp_max_x10;
    uint16_t temp_delay_s;
    uint16_t door_max_s;
};

void node_config_load();
const NodeConfig& node_config();

// Pure validation, also used by the host tests.
bool node_config_valid_temp_max(int16_t temp_max_x10);
bool node_config_valid_delay(uint16_t seconds);

// Applies a set_config. Fields equal to TEMP_MAX_UNCHANGED / DELAY_UNCHANGED keep the
// current value. Returns false (and changes nothing) if any given field is out of range.
// *changed tells whether anything was different and had to be written to flash.
bool node_config_apply(int16_t temp_max_x10, uint16_t temp_delay_s, uint16_t door_max_s,
                       bool* changed);

// A local change (web page, console) stays "pending" until CoreIOT confirms it with a
// set_config. The flag survives a reboot, so the config report is sent again until then.
bool node_config_local_pending();
void node_config_set_local_pending(bool pending);
