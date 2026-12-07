#include "wifi_link.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>

#include "config.h"
#include "secrets.h"

namespace {

enum class State : uint8_t { Off, Connecting, Up, ApOnly };

State state = State::Off;
uint32_t state_since_ms = 0;
const uint8_t router_bssid[6] = WIFI_BSSID;

bool bssid_given() {
    for (uint8_t b : router_bssid) {
        if (b != 0) {
            return true;
        }
    }
    return false;
}

void lock_channel() {
    // Only allowed while STA is not connected. Keeps ESP-NOW and the AP on WIFI_CHANNEL.
    esp_wifi_set_channel(WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);
}

void enter(State next) {
    state = next;
    state_since_ms = millis();
}

void start_sta() {
    WiFi.setAutoReconnect(true);
    WiFi.begin(WIFI_SSID, WIFI_PASS, WIFI_CHANNEL, bssid_given() ? router_bssid : nullptr, true);
    enter(State::Connecting);
    Serial.printf("[wifi] joining \"%s\" on channel %d\n", WIFI_SSID, WIFI_CHANNEL);
}

void stop_sta(const char* why) {
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false, false);  // keep the STA interface: ESP-NOW peers use it
    lock_channel();
    enter(State::ApOnly);
    Serial.printf("[wifi] AP only on channel %d (%s), retry in %lu s\n", WIFI_CHANNEL, why,
                  static_cast<unsigned long>(WIFI_RETRY_PERIOD_MS / 1000));
}

}  // namespace

void wifi_link_init() {
    if (state != State::Off) {
        return;  // already running
    }
    WiFi.persistent(false);
    WiFi.mode(WIFI_AP_STA);
    WiFi.setSleep(false);  // keep the radio listening, or ESP-NOW downlink is missed

    char ap_ssid[24];
    snprintf(ap_ssid, sizeof(ap_ssid), "ColdNode-%d", NODE_ID);
    WiFi.softAP(ap_ssid, NODE_AP_PASS, WIFI_CHANNEL);
    lock_channel();
    Serial.printf("[wifi] AP \"%s\" at %s, STA MAC %s\n", ap_ssid,
                  WiFi.softAPIP().toString().c_str(), WiFi.macAddress().c_str());
    start_sta();
}

void wifi_link_tick() {
    const uint32_t now = millis();
    switch (state) {
        case State::Off:
            break;
        case State::Connecting:
            if (WiFi.status() == WL_CONNECTED) {
                if (WiFi.channel() != WIFI_CHANNEL) {
                    Serial.printf("[wifi] router is on channel %d, not %d\n", WiFi.channel(),
                                  WIFI_CHANNEL);
                    stop_sta("router on wrong channel");
                    break;
                }
                enter(State::Up);
                Serial.printf("[wifi] STA up, IP %s, channel %d\n",
                              WiFi.localIP().toString().c_str(), WiFi.channel());
            } else if (now - state_since_ms > WIFI_CONNECT_TIMEOUT_MS) {
                stop_sta("no router after 10 s");
            }
            break;
        case State::Up:
            if (WiFi.status() != WL_CONNECTED) {
                Serial.println("[wifi] router lost");
                enter(State::Connecting);  // auto-reconnect is on; give it 10 s
            } else if (WiFi.channel() != WIFI_CHANNEL) {
                stop_sta("router changed channel");
            }
            break;
        case State::ApOnly:
            if (now - state_since_ms > WIFI_RETRY_PERIOD_MS) {
                start_sta();
            }
            break;
    }
}

bool wifi_link_sta_up() {
    return state == State::Up && WiFi.status() == WL_CONNECTED;
}

uint8_t wifi_link_channel() {
    uint8_t primary = 0;
    wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE;
    if (esp_wifi_get_channel(&primary, &second) != ESP_OK) {
        return 0;
    }
    return primary;
}

const char* wifi_link_state_name() {
    switch (state) {
        case State::Off:
            return "off";
        case State::Connecting:
            return "connecting";
        case State::Up:
            return "sta_up";
        case State::ApOnly:
            return "ap_only";
    }
    return "?";
}

void wifi_link_retry_now() {
    if (state == State::ApOnly) {
        start_sta();
    }
}
