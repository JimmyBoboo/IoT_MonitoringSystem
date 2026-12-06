#pragma once

#include <stdint.h>

// Member A. WiFi module used by T07 (node web page) and T14 (OTA download).
// ESP-NOW shares the one radio, so every link must stay on WIFI_CHANNEL:
//  - Mode is always AP+STA. The node's own AP ("ColdNode-<id>") runs on WIFI_CHANNEL.
//  - STA joins the router with the stored channel and BSSID, so it does not scan around.
//  - No router after 10 s: stop trying (AP only, channel re-locked), retry every 5 min
//    (Lab 4 state machine, timeout branch).
//  - Router found on another channel: disconnect at once, because ESP-NOW would break.
// wifi_link_init() is idempotent: Member B's web_server_start() may call it again.

void wifi_link_init();
void wifi_link_tick();
bool wifi_link_sta_up();         // associated with the router, has an IP
uint8_t wifi_link_channel();     // channel the radio is on now
const char* wifi_link_state_name();
void wifi_link_retry_now();      // try the router again (e.g. before OTA)
