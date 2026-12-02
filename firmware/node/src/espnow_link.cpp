#include "espnow_link.h"

void espnow_link_init() {
    // TODO: register the send callback and the receiver peer on the locked channel.
}

bool espnow_link_send(const node_msg_t& message) {
    (void)message;
    // TODO: esp_now_send(), then retry up to 3 times on failure.
    return false;
}
