#pragma once

#include <stdint.h>

// Tech Spec v2, section 6. Must match docs/message-format.md and the receiver copy.

constexpr uint8_t NODE_FRIDGE = 1;
constexpr uint8_t NODE_FREEZER = 2;

constexpr uint8_t MSG_TELEMETRY = 0;
constexpr uint8_t MSG_DOOR_EVENT = 1;
constexpr uint8_t MSG_COMMAND_ACK = 2;
constexpr uint8_t MSG_CONFIG_REPORT = 3;

constexpr uint8_t CMD_SET_CONFIG = 1;
constexpr uint8_t CMD_SILENCE_ALARM = 2;
constexpr uint8_t CMD_START_OTA = 3;
constexpr uint8_t CMD_PING = 4;

constexpr uint8_t STATUS_SENSOR_OK = 1u << 0;
constexpr uint8_t STATUS_WIFI_UP = 1u << 1;
constexpr uint8_t STATUS_LOCAL_ALARM = 1u << 2;

constexpr int16_t TEMP_MAX_FRIDGE_X10 = 50;
constexpr int16_t TEMP_MAX_FREEZER_X10 = -150;
constexpr uint16_t TEMP_DELAY_DEMO_S = 15;
constexpr uint16_t DOOR_MAX_DEMO_S = 20;
constexpr uint16_t TEMP_DELAY_OPERATING_S = 300;
constexpr uint16_t DOOR_MAX_OPERATING_S = 120;

typedef struct __attribute__((packed)) {
    uint8_t node_id;
    uint8_t msg_type;
    int16_t temp_c_x10;
    uint16_t hum_x10;
    uint8_t door_open;
    uint8_t status;
    uint32_t seq;
    uint32_t uptime_s;
    int16_t temp_max_x10;
    uint16_t fw_build;
} node_msg_t;

typedef struct __attribute__((packed)) {
    uint8_t node_id;
    uint8_t cmd;
    int16_t temp_max_x10;
    uint16_t temp_delay_s;
    uint16_t door_max_s;
    uint32_t cmd_seq;
} node_cmd_t;

static_assert(sizeof(node_msg_t) == 20, "node_msg_t must be 20 bytes");
static_assert(sizeof(node_cmd_t) == 12, "node_cmd_t must be 12 bytes");
