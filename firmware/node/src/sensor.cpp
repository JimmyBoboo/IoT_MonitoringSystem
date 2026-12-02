#include "sensor.h"

void sensor_init() {
    // TODO: start I2C, DHT20, reed interrupt, and load temp_max from Preferences.
}

void sensor_tick() {
    // TODO: read DHT20 every 30 s. Send a door event immediately on a debounced change.
    // TODO: drive the local LED or buzzer when temp_max is exceeded (FR12).
}
