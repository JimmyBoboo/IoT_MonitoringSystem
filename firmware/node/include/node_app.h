#pragma once

#include <stdint.h>

#include "protocol.h"

// Node application logic. Member A.
// - Telemetry every 30 s, every 5 s while over threshold, door open or alarm active
//   (so RuleChain sees a breach within seconds of its delay window ending).
// - Door event (msg_type 1) at once on every debounced change.
// - Commands from the gateway: set_config, silence_alarm, start_ota, ping. Each accepted
//   command is acked (msg_type 2, seq = cmd_seq); a refused one (out of range, unknown)
//   is acked with STATUS_COMMAND_REJECTED, so the gateway knows at once.
// - Config report (msg_type 3, STATUS_LOCAL_CONFIG) only for a LOCAL change (web page,
//   serial console), repeated until CoreIOT confirms it with set_config, never in answer
//   to set_config: that would loop through CoreIOT.
// - BOOT button: short press silences the local alarm, hold 3 s starts a TC2 burst.
// - Serial console (115200): type "help".

void node_app_init();
void node_app_tick();

// Pure helpers, exposed for host tests.
int16_t node_app_to_x10(float value);
void node_app_build_message(uint8_t msg_type, uint32_t seq, node_msg_t* out);
