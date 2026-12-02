#pragma once

// Member A. WiFi module used by T07 and T14.
// AP+STA. STA joins with a stored channel and BSSID so the radio never scans
// and never leaves the ESP-NOW channel. No router after 10 s means AP only,
// same channel (Lab 4 state machine).

void wifi_link_init();
bool wifi_link_sta_up();
