#include "espnow_link.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_idf_version.h>
#include <esp_now.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <string.h>

#include "config.h"
#include "key_hex.h"
#include "secrets.h"

namespace {

const uint8_t receiver_mac[6] = RECEIVER_MAC;
SemaphoreHandle_t send_done = nullptr;
QueueHandle_t cmd_queue = nullptr;
volatile bool last_send_ok = false;
bool ready = false;
EspnowStats stats = {0, 0, 0, 0, 0};

void on_sent_status(esp_now_send_status_t status) {
    last_send_ok = (status == ESP_NOW_SEND_SUCCESS);
    if (send_done != nullptr) {
        xSemaphoreGive(send_done);
    }
}

uint8_t own_mac[6];

void on_received(const uint8_t* mac, const uint8_t* dest, const uint8_t* data, int len) {
    // dest is null on ESP-IDF 4.4, where the callback does not report it.
    if (memcmp(mac, receiver_mac, 6) != 0 || len != static_cast<int>(sizeof(node_cmd_t)) ||
        (dest != nullptr && memcmp(dest, own_mac, 6) != 0)) {
        stats.cmds_rejected++;
        return;
    }
    node_cmd_t cmd;
    memcpy(&cmd, data, sizeof(cmd));
    if (cmd.node_id != NODE_ID) {
        stats.cmds_rejected++;
        return;
    }
    stats.cmds_received++;
    xQueueSend(cmd_queue, &cmd, 0);  // runs in the WiFi task, not an ISR
}

// Callback signatures changed between ESP-IDF 4.4 (Arduino-ESP32 2.x), 5.x and 5.5.
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
void send_cb(const wifi_tx_info_t* info, esp_now_send_status_t status) {
    (void)info;
    on_sent_status(status);
}
#else
void send_cb(const uint8_t* mac, esp_now_send_status_t status) {
    (void)mac;
    on_sent_status(status);
}
#endif

#if ESP_IDF_VERSION_MAJOR >= 5
void recv_cb(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
    on_received(info->src_addr, info->des_addr, data, len);
}
#else
void recv_cb(const uint8_t* mac, const uint8_t* data, int len) {
    on_received(mac, nullptr, data, len);
}
#endif

bool mac_is_zero(const uint8_t* mac) {
    for (uint8_t i = 0; i < 6; i++) {
        if (mac[i] != 0) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool espnow_link_init() {
    if (ready) {
        return true;
    }
    static_assert(sizeof(ESPNOW_PMK) - 1 == KEY_HEX_LEN, "ESPNOW_PMK must be 32 hex characters");
    static_assert(sizeof(ESPNOW_LMK) - 1 == KEY_HEX_LEN, "ESPNOW_LMK must be 32 hex characters");
    uint8_t pmk[ESP_NOW_KEY_LEN];
    uint8_t lmk[ESP_NOW_KEY_LEN];
    if (!decode_hex_key(ESPNOW_PMK, pmk) || !decode_hex_key(ESPNOW_LMK, lmk)) {
        Serial.println("[espnow] ESPNOW_PMK / ESPNOW_LMK are not valid hex keys");
        return false;
    }
    WiFi.macAddress(own_mac);

    send_done = xSemaphoreCreateBinary();
    cmd_queue = xQueueCreate(8, sizeof(node_cmd_t));
    if (esp_now_init() != ESP_OK) {
        Serial.println("[espnow] init failed (WiFi not started?)");
        return false;
    }
    esp_now_set_pmk(pmk);
    esp_now_register_send_cb(send_cb);
    esp_now_register_recv_cb(recv_cb);

    if (mac_is_zero(receiver_mac)) {
        Serial.println("[espnow] RECEIVER_MAC is all zeros: set it in secrets.h");
    }
    esp_now_peer_info_t peer;
    memset(&peer, 0, sizeof(peer));
    memcpy(peer.peer_addr, receiver_mac, 6);
    peer.channel = 0;  // current channel, which wifi_link keeps at WIFI_CHANNEL
    peer.ifidx = WIFI_IF_STA;
    peer.encrypt = true;
    memcpy(peer.lmk, lmk, ESP_NOW_KEY_LEN);
    const esp_err_t err = esp_now_add_peer(&peer);
    if (err != ESP_OK) {
        Serial.printf("[espnow] add peer failed: %d\n", static_cast<int>(err));
        return false;
    }
    ready = true;
    Serial.printf("[espnow] ready, receiver %02X:%02X:%02X:%02X:%02X:%02X, encrypted\n",
                  receiver_mac[0], receiver_mac[1], receiver_mac[2], receiver_mac[3],
                  receiver_mac[4], receiver_mac[5]);
    return true;
}

bool espnow_link_send_with_retries(const node_msg_t& message, uint8_t retries) {
#ifdef OTA_TEST_NO_LINK
    // Rollback demo build (TC8b): this image never reaches the receiver, so OTA rolls back.
    (void)message;
    (void)retries;
    stats.sent_failed++;
    return false;
#endif
    if (!ready) {
        stats.sent_failed++;
        return false;
    }
    for (uint8_t attempt = 0; attempt <= retries; attempt++) {
        if (attempt > 0) {
            stats.retries++;
            delay(5 + 10 * attempt);  // small back-off
        }
        xSemaphoreTake(send_done, 0);  // clear a stale completion
        last_send_ok = false;
        if (esp_now_send(receiver_mac, reinterpret_cast<const uint8_t*>(&message),
                         sizeof(message)) != ESP_OK) {
            continue;
        }
        if (xSemaphoreTake(send_done, pdMS_TO_TICKS(ESPNOW_SEND_TIMEOUT_MS)) == pdTRUE &&
            last_send_ok) {
            stats.sent_ok++;
            return true;
        }
    }
    stats.sent_failed++;
    return false;
}

bool espnow_link_send(const node_msg_t& message) {
    return espnow_link_send_with_retries(message, ESPNOW_MAX_RETRIES);
}

bool espnow_link_take_command(node_cmd_t* out) {
    if (cmd_queue == nullptr) {
        return false;
    }
    return xQueueReceive(cmd_queue, out, 0) == pdTRUE;
}

EspnowStats espnow_link_stats() {
    return stats;
}
