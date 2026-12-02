#pragma once

// FR1, FR12. Member A.
// DHT20 on I2C GPIO 11 (SDA) and GPIO 12 (SCL), address 0x38. Lab 3 layout.
// Reed switch on interrupt with a 50 ms debounce, so a door event is sent at once.
// temp_max is stored in flash (Preferences). The local LED or buzzer runs when
// that threshold is exceeded, even if the gateway is offline.

void sensor_init();
void sensor_tick();
