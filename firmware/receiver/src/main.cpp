#include <Arduino.h>

#include "protocol.h"

// Receiver. Member A, T06.
// No decisions of its own, so a later Raspberry Pi with a radio can replace it.
// Accept ESP-NOW only from allow-listed MACs. Add RSSI. Write one JSON line per
// packet at 115200 baud. Read command lines from serial, pack node_cmd_t, and
// send them to that node's MAC.

static const uint8_t ALLOWED_MACS[][6] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00},  // TODO: fridge-1 MAC
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00},  // TODO: freezer-1 MAC
};

void setup() {
    (void)ALLOWED_MACS;
    // TODO: Serial.begin(115200), ESP-NOW on the locked channel, recv callback.
}

void loop() {
    // TODO: write one telemetry JSON line per uplink packet, including rssi.
    // TODO: read one command JSON line, pack node_cmd_t, send it to the node MAC.
}
