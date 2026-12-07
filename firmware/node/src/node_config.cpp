#include "node_config.h"

#include <Arduino.h>
#include <Preferences.h>

#include "protocol.h"
#include "secrets.h"

namespace {

NodeConfig cfg;
bool local_pending = false;

NodeConfig factory_defaults() {
    NodeConfig d;
    d.temp_max_x10 = (NODE_ID == NODE_FREEZER) ? TEMP_MAX_FREEZER_X10 : TEMP_MAX_FRIDGE_X10;
#if DEMO_DELAYS
    d.temp_delay_s = TEMP_DELAY_DEMO_S;
    d.door_max_s = DOOR_MAX_DEMO_S;
#else
    d.temp_delay_s = TEMP_DELAY_OPERATING_S;
    d.door_max_s = DOOR_MAX_OPERATING_S;
#endif
    return d;
}

void save(const NodeConfig& c) {
    Preferences prefs;
    if (!prefs.begin("node", false)) {
        Serial.println("[config] cannot open flash namespace");
        return;
    }
    prefs.putShort("temp_max", c.temp_max_x10);
    prefs.putUShort("temp_delay", c.temp_delay_s);
    prefs.putUShort("door_max", c.door_max_s);
    prefs.end();
}

}  // namespace

bool node_config_valid_temp_max(int16_t temp_max_x10) {
    return temp_max_x10 >= TEMP_MAX_MIN_X10 && temp_max_x10 <= TEMP_MAX_MAX_X10;
}

bool node_config_valid_delay(uint16_t seconds) {
    return seconds >= DELAY_MIN_S && seconds <= DELAY_MAX_S;
}

void node_config_load() {
    const NodeConfig d = factory_defaults();
    Preferences prefs;
    if (prefs.begin("node", true)) {
        cfg.temp_max_x10 = prefs.getShort("temp_max", d.temp_max_x10);
        cfg.temp_delay_s = prefs.getUShort("temp_delay", d.temp_delay_s);
        cfg.door_max_s = prefs.getUShort("door_max", d.door_max_s);
        local_pending = prefs.getUChar("pending", 0) != 0;
        prefs.end();
    } else {
        cfg = d;  // namespace does not exist yet on a fresh board
    }
    if (!node_config_valid_temp_max(cfg.temp_max_x10)) {
        cfg.temp_max_x10 = d.temp_max_x10;
    }
    if (!node_config_valid_delay(cfg.temp_delay_s)) {
        cfg.temp_delay_s = d.temp_delay_s;
    }
    if (!node_config_valid_delay(cfg.door_max_s)) {
        cfg.door_max_s = d.door_max_s;
    }
    Serial.printf("[config] temp_max %.1f C, temp_delay %u s, door_max %u s\n",
                  cfg.temp_max_x10 / 10.0, cfg.temp_delay_s, cfg.door_max_s);
}

const NodeConfig& node_config() {
    return cfg;
}

bool node_config_apply(int16_t temp_max_x10, uint16_t temp_delay_s, uint16_t door_max_s,
                       bool* changed) {
    NodeConfig next = cfg;
    if (temp_max_x10 != TEMP_MAX_UNCHANGED) {
        if (!node_config_valid_temp_max(temp_max_x10)) {
            return false;
        }
        next.temp_max_x10 = temp_max_x10;
    }
    if (temp_delay_s != DELAY_UNCHANGED) {
        if (!node_config_valid_delay(temp_delay_s)) {
            return false;
        }
        next.temp_delay_s = temp_delay_s;
    }
    if (door_max_s != DELAY_UNCHANGED) {
        if (!node_config_valid_delay(door_max_s)) {
            return false;
        }
        next.door_max_s = door_max_s;
    }
    const bool diff = next.temp_max_x10 != cfg.temp_max_x10 ||
                      next.temp_delay_s != cfg.temp_delay_s || next.door_max_s != cfg.door_max_s;
    if (diff) {
        cfg = next;
        save(cfg);
        Serial.printf("[config] now temp_max %.1f C, temp_delay %u s, door_max %u s\n",
                      cfg.temp_max_x10 / 10.0, cfg.temp_delay_s, cfg.door_max_s);
    }
    if (changed != nullptr) {
        *changed = diff;
    }
    return true;
}

bool node_config_local_pending() {
    return local_pending;
}

void node_config_set_local_pending(bool pending) {
    if (pending == local_pending) {
        return;
    }
    local_pending = pending;
    Preferences prefs;
    if (prefs.begin("node", false)) {
        prefs.putUChar("pending", pending ? 1 : 0);
        prefs.end();
    }
}
