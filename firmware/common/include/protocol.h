#pragma once

#include <stdint.h>

// Tech Spec v2, section 6. Must match docs/message-format.md.
// One copy shared by the node and the receiver (both projects add -I ../common/include),
// so the two sides can no longer drift apart.

constexpr uint8_t NODE_FRIDGE = 1;
constexpr uint8_t NODE_FREEZER = 2;
constexpr uint8_t NODE_COUNT = 2;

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
// bit3: a local threshold change is waiting for CoreIOT to confirm it with set_config.
constexpr uint8_t STATUS_LOCAL_CONFIG = 1u << 3;
// bits 4-6 reserved (OTA progress goes to CoreIOT as fw_state telemetry over HTTP).
// bit7: only in an ack, the node refused the command (out of range, unknown).
constexpr uint8_t STATUS_COMMAND_REJECTED = 1u << 7;

constexpr int16_t TEMP_MAX_FRIDGE_X10 = 50;
constexpr int16_t TEMP_MAX_FREEZER_X10 = -150;
constexpr uint16_t TEMP_DELAY_DEMO_S = 15;
constexpr uint16_t DOOR_MAX_DEMO_S = 20;
constexpr uint16_t TEMP_DELAY_OPERATING_S = 300;
constexpr uint16_t DOOR_MAX_OPERATING_S = 120;

// set_config sentinels (extension agreed in docs/message-format.md):
// a field carrying one of these values leaves the node's current setting unchanged.
constexpr int16_t TEMP_MAX_UNCHANGED = INT16_MIN;
constexpr uint16_t DELAY_UNCHANGED = 0;

// Valid ranges, identical to the RuleChain check (-30 to 15 degC).
constexpr int16_t TEMP_MAX_MIN_X10 = -300;
constexpr int16_t TEMP_MAX_MAX_X10 = 150;
constexpr uint16_t DELAY_MIN_S = 5;
constexpr uint16_t DELAY_MAX_S = 3600;

// temp_c_x10 / hum_x10 value sent when the sensor has no valid reading
// (sensor_ok is then 0 and the receiver prints null).
constexpr int16_t TEMP_INVALID_X10 = INT16_MIN;
constexpr uint16_t HUM_INVALID_X10 = 0xFFFF;

typedef struct __attribute__((packed)) {
    uint8_t node_id;       // 1 = fridge-1, 2 = freezer-1
    uint8_t msg_type;      // 0 telemetry, 1 door event, 2 command ack, 3 config report
    int16_t temp_c_x10;    // 0.1 degC, e.g. -182 = -18.2 degC
    uint16_t hum_x10;      // 0.1 %RH
    uint8_t door_open;     // 0 closed, 1 open
    uint8_t status;        // bit0 sensor_ok, bit1 wifi_up, bit2 local_alarm
    uint32_t seq;          // sequence number; for an ack, the cmd_seq it confirms
    uint32_t uptime_s;
    int16_t temp_max_x10;  // threshold the node is using now
    uint16_t fw_build;     // firmware build number
} node_msg_t;

typedef struct __attribute__((packed)) {
    uint8_t node_id;
    uint8_t cmd;            // 1 set_config, 2 silence_alarm, 3 start_ota, 4 ping
    int16_t temp_max_x10;   // TEMP_MAX_UNCHANGED = keep
    uint16_t temp_delay_s;  // DELAY_UNCHANGED = keep
    uint16_t door_max_s;    // DELAY_UNCHANGED = keep
    uint32_t cmd_seq;       // echoed back in the ack
} node_cmd_t;

static_assert(sizeof(node_msg_t) == 20, "node_msg_t must be 20 bytes");
static_assert(sizeof(node_cmd_t) == 12, "node_cmd_t must be 12 bytes");
