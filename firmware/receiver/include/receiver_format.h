#pragma once

#include <stddef.h>
#include <stdint.h>

#include "protocol.h"

// Pure formatting and parsing for the receiver's USB serial line (no radio, no Arduino),
// so it can be unit-tested on a PC. Line formats: docs/message-format.md.

// Writes one JSON line (without newline) for an uplink packet. Returns its length,
// or 0 if msg_type is unknown or the buffer is too small.
size_t format_uplink(const node_msg_t& msg, int rssi, char* out, size_t out_size);

enum class CmdParse : uint8_t { Ok, NotJson, MissingField, UnknownCmd, BadNode, OutOfRange };

// Parses a gateway command line into node_cmd_t. Missing set_config fields become
// TEMP_MAX_UNCHANGED / DELAY_UNCHANGED.
CmdParse parse_command_line(const char* line, node_cmd_t* out);
const char* cmd_parse_error_name(CmdParse result);

// "-18.2", "5.0", "0.0" from tenths, without floating point.
void format_x10(int32_t tenths, char* out, size_t out_size);
