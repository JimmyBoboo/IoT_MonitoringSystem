#pragma once

// T07, FR3. Member B. This file may call wifi_link_init() and must not
// configure the radio itself.
// http://<node-ip>/ shows temperature, humidity, door state, and thresholds.
// The page polls a JSON endpoint. Changing temp_max requires a PIN. The node
// stores the new value and sends a config report (msg_type 3).

void web_server_start();
