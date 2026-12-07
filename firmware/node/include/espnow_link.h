#pragma once

#include <stdint.h>

#include "protocol.h"

// T06, FR2. Member A.
// Uplink: node_msg_t to the receiver MAC, encrypted (PMK/LMK), retried up to 3 times
// when the send callback reports no MAC-layer ACK.
// Downlink: node_cmd_t from the receiver, queued for the main loop.
// Call after wifi_link_init(): ESP-NOW needs the radio started and the channel locked.

bool espnow_link_init();
// Blocking for at most (1 + retries) * 100 ms. Call from the main loop only.
bool espnow_link_send(const node_msg_t& message);
bool espnow_link_send_with_retries(const node_msg_t& message, uint8_t retries);
// Pops one command addressed to this node. Returns false when the queue is empty.
bool espnow_link_take_command(node_cmd_t* out);

struct EspnowStats {
    uint32_t sent_ok;
    uint32_t sent_failed;   // gave up after all retries
    uint32_t retries;
    uint32_t cmds_received;
    uint32_t cmds_rejected;  // wrong sender, size or node_id
};
EspnowStats espnow_link_stats();
