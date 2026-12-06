#pragma once
#include <cstdint>
#include <vector>
#include "esp_err.h"
#include "esp_idf_version.h"
#include "esp_wifi.h"
#define ESP_NOW_KEY_LEN 16
#define ESP_NOW_ETH_ALEN 6
typedef enum { ESP_NOW_SEND_SUCCESS = 0, ESP_NOW_SEND_FAIL } esp_now_send_status_t;
typedef struct {
    uint8_t peer_addr[6]; uint8_t lmk[16]; uint8_t channel; wifi_interface_t ifidx; bool encrypt; void* priv;
} esp_now_peer_info_t;
typedef struct { uint8_t* src_addr; uint8_t* des_addr; wifi_pkt_rx_ctrl_t* rx_ctrl; } esp_now_recv_info_t;
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
typedef void (*esp_now_send_cb_t)(const wifi_tx_info_t*, esp_now_send_status_t);
#else
typedef void (*esp_now_send_cb_t)(const uint8_t*, esp_now_send_status_t);
#endif
#if ESP_IDF_VERSION_MAJOR >= 5
typedef void (*esp_now_recv_cb_t)(const esp_now_recv_info_t*, const uint8_t*, int);
#else
typedef void (*esp_now_recv_cb_t)(const uint8_t*, const uint8_t*, int);
#endif
namespace mock {
struct Sent { uint8_t mac[6]; std::vector<uint8_t> data; };
extern std::vector<Sent> espnow_sent;
extern int espnow_fail_next;   // number of upcoming sends that get no MAC ack
extern esp_now_send_cb_t send_cb;
extern esp_now_recv_cb_t recv_cb;
extern std::vector<esp_now_peer_info_t> peers;
void espnow_deliver(const uint8_t* mac, const void* data, int len, int rssi, const uint8_t* dest = nullptr);
}
esp_err_t esp_now_init();
esp_err_t esp_now_set_pmk(const uint8_t*);
esp_err_t esp_now_register_send_cb(esp_now_send_cb_t);
esp_err_t esp_now_register_recv_cb(esp_now_recv_cb_t);
esp_err_t esp_now_add_peer(const esp_now_peer_info_t*);
esp_err_t esp_now_send(const uint8_t*, const uint8_t*, size_t);
