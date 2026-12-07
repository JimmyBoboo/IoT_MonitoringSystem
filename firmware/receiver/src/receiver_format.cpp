#include "receiver_format.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "mini_json.h"

void format_x10(int32_t tenths, char* out, size_t out_size) {
    const bool negative = tenths < 0;
    const uint32_t magnitude = static_cast<uint32_t>(negative ? -static_cast<int64_t>(tenths) : tenths);
    snprintf(out, out_size, "%s%lu.%lu", negative ? "-" : "", static_cast<unsigned long>(magnitude / 10),
             static_cast<unsigned long>(magnitude % 10));
}

size_t format_uplink(const node_msg_t& m, int rssi, char* out, size_t out_size) {
    char temp_max[12];
    format_x10(m.temp_max_x10, temp_max, sizeof(temp_max));
    int n = 0;
    switch (m.msg_type) {
        case MSG_TELEMETRY:
        case MSG_DOOR_EVENT: {
            const bool sensor_ok = (m.status & STATUS_SENSOR_OK) != 0;
            char temp[12] = "null";
            char hum[12] = "null";
            if (sensor_ok && m.temp_c_x10 != TEMP_INVALID_X10) {
                format_x10(m.temp_c_x10, temp, sizeof(temp));
            }
            if (sensor_ok && m.hum_x10 != HUM_INVALID_X10) {
                format_x10(m.hum_x10, hum, sizeof(hum));
            }
            n = snprintf(out, out_size,
                         "{\"node_id\":%u,\"type\":\"%s\",\"temperature\":%s,\"humidity\":%s,"
                         "\"door_open\":%s,\"sensor_ok\":%s,\"seq\":%lu,\"rssi\":%d,"
                         "\"temp_max\":%s,\"fw_build\":%u}",
                         m.node_id, m.msg_type == MSG_TELEMETRY ? "telemetry" : "door_event", temp,
                         hum, m.door_open ? "true" : "false", sensor_ok ? "true" : "false",
                         static_cast<unsigned long>(m.seq), rssi, temp_max, m.fw_build);
            break;
        }
        case MSG_COMMAND_ACK:
            n = snprintf(out, out_size,
                         "{\"node_id\":%u,\"type\":\"ack\",\"cmd_seq\":%lu,\"ok\":%s,\"temp_max\":%s,"
                         "\"fw_build\":%u,\"rssi\":%d}",
                         m.node_id, static_cast<unsigned long>(m.seq),
                         (m.status & STATUS_COMMAND_REJECTED) ? "false" : "true", temp_max, m.fw_build,
                         rssi);
            break;
        case MSG_CONFIG_REPORT:
            n = snprintf(out, out_size,
                         "{\"node_id\":%u,\"type\":\"config_report\",\"temp_max\":%s,"
                         "\"local_request\":%s,\"seq\":%lu,\"fw_build\":%u,\"rssi\":%d}",
                         m.node_id, temp_max, (m.status & STATUS_LOCAL_CONFIG) ? "true" : "false",
                         static_cast<unsigned long>(m.seq), m.fw_build, rssi);
            break;
        default:
            return 0;
    }
    if (n <= 0 || static_cast<size_t>(n) >= out_size) {
        return 0;
    }
    return static_cast<size_t>(n);
}

namespace {

bool round_x10(double value, int16_t* out) {
    const double scaled = value * 10.0;
    const double r = scaled >= 0 ? floor(scaled + 0.5) : ceil(scaled - 0.5);
    if (r < -32767.0 || r > 32767.0) {
        return false;
    }
    *out = static_cast<int16_t>(r);
    return true;
}

bool optional_delay(const char* line, const char* key, uint16_t* out) {
    double v = 0;
    if (!mini_json::get_number(line, key, &v)) {
        *out = DELAY_UNCHANGED;
        return true;
    }
    if (v < DELAY_MIN_S || v > DELAY_MAX_S) {
        return false;
    }
    *out = static_cast<uint16_t>(v);
    return true;
}

}  // namespace

CmdParse parse_command_line(const char* line, node_cmd_t* out) {
    memset(out, 0, sizeof(*out));
    while (*line == ' ' || *line == '\t') {
        line++;
    }
    if (*line != '{') {
        return CmdParse::NotJson;
    }
    double node_id = 0;
    double cmd_seq = 0;
    char cmd[20];
    if (!mini_json::get_number(line, "node_id", &node_id) ||
        !mini_json::get_number(line, "cmd_seq", &cmd_seq) ||
        !mini_json::get_string(line, "cmd", cmd, sizeof(cmd))) {
        return CmdParse::MissingField;
    }
    if (node_id < 1 || node_id > NODE_COUNT) {
        return CmdParse::BadNode;
    }
    out->node_id = static_cast<uint8_t>(node_id);
    out->cmd_seq = static_cast<uint32_t>(cmd_seq);
    out->temp_max_x10 = TEMP_MAX_UNCHANGED;
    out->temp_delay_s = DELAY_UNCHANGED;
    out->door_max_s = DELAY_UNCHANGED;

    if (strcmp(cmd, "set_config") == 0) {
        out->cmd = CMD_SET_CONFIG;
        double t = 0;
        if (mini_json::get_number(line, "temp_max", &t)) {
            int16_t x10 = 0;
            if (!round_x10(t, &x10) || x10 < TEMP_MAX_MIN_X10 || x10 > TEMP_MAX_MAX_X10) {
                return CmdParse::OutOfRange;
            }
            out->temp_max_x10 = x10;
        }
        uint16_t temp_delay = DELAY_UNCHANGED;  // locals: no pointers into the packed struct
        uint16_t door_max = DELAY_UNCHANGED;
        if (!optional_delay(line, "temp_delay_s", &temp_delay) ||
            !optional_delay(line, "door_max_s", &door_max)) {
            return CmdParse::OutOfRange;
        }
        out->temp_delay_s = temp_delay;
        out->door_max_s = door_max;
    } else if (strcmp(cmd, "silence_alarm") == 0) {
        out->cmd = CMD_SILENCE_ALARM;
    } else if (strcmp(cmd, "start_ota") == 0) {
        out->cmd = CMD_START_OTA;
    } else if (strcmp(cmd, "ping") == 0) {
        out->cmd = CMD_PING;
    } else {
        return CmdParse::UnknownCmd;
    }
    return CmdParse::Ok;
}

const char* cmd_parse_error_name(CmdParse result) {
    switch (result) {
        case CmdParse::Ok:
            return "ok";
        case CmdParse::NotJson:
            return "not_json";
        case CmdParse::MissingField:
            return "missing_field";
        case CmdParse::UnknownCmd:
            return "unknown_cmd";
        case CmdParse::BadNode:
            return "bad_node_id";
        case CmdParse::OutOfRange:
            return "out_of_range";
    }
    return "?";
}
