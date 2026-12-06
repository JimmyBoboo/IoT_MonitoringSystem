#pragma once

// T07, FR3. Member B. This file may call wifi_link_init() and must not
// configure the radio itself.
// http://<node-ip>/ shows temperature, humidity, door state, and thresholds.
// The page polls a JSON endpoint. Changing temp_max requires a PIN. The node
// stores the new value and sends a config report (msg_type 3).
//
// Data for the page comes from node_api.h (Member A):
//   node_snapshot()            current values, thresholds, alarm and link state
//   node_request_temp_max(c)   after the PIN check; the main loop stores the value
//                              and sends the config report over ESP-NOW
//   node_request_silence()     optional "silence alarm" button

void web_server_start();

// Called from loop() every pass (about every 2 ms). Put server.handleClient() here,
// or leave it empty if web_server_start() creates its own FreeRTOS task (Lab 4 style).
// main.cpp has a weak empty default, so this may stay unimplemented.
void web_server_tick();