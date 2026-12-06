#pragma once
#include <cstdint>
#include <cstdio>
#include "Arduino.h"
#include "esp_wifi.h"
typedef enum { WIFI_OFF = 0, WIFI_STA = 1, WIFI_AP = 2, WIFI_AP_STA = 3 } wifi_mode_t;
typedef enum { WL_IDLE_STATUS = 0, WL_CONNECTED = 3, WL_DISCONNECTED = 6 } wl_status_t;
namespace mock { extern bool wifi_connected; extern uint8_t router_channel; }
class IPAddress {
public:
    String toString() const { return String("192.168.1.50"); }
};
class WiFiClass {
public:
    void persistent(bool) {}
    bool mode(wifi_mode_t) { return true; }
    void setSleep(bool) {}
    bool softAP(const char*, const char*, int) { return true; }
    IPAddress softAPIP() { return IPAddress(); }
    IPAddress localIP() { return IPAddress(); }
    String macAddress() { return String("AA:BB:CC:DD:EE:01"); }
    uint8_t* macAddress(uint8_t* m) { for (int i = 0; i < 6; i++) m[i] = 0xA0 + i; return m; }
    void setAutoReconnect(bool) {}
    wl_status_t begin(const char*, const char*, int32_t, const uint8_t*, bool) { return WL_DISCONNECTED; }
    bool disconnect(bool = false, bool = false) { return true; }
    wl_status_t status() { return mock::wifi_connected ? WL_CONNECTED : WL_DISCONNECTED; }
    int32_t channel() { return mock::router_channel; }
};
extern WiFiClass WiFi;
class WiFiClient {
public:
    virtual ~WiFiClient() {}
    size_t available();
    int readBytes(uint8_t* buf, size_t n);
};
