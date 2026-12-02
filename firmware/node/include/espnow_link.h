#pragma once

#include "protocol.h"

// T06, FR2. Member A.
// Send node_msg_t to the receiver MAC. Retry up to 3 times when the send callback fails.
// ESP-NOW is encrypted (PMK/LMK). The receiver and the router share one channel.

void espnow_link_init();
bool espnow_link_send(const node_msg_t& message);
