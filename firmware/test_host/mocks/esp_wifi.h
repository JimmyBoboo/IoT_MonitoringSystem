#pragma once
#include <cstdint>
#include "esp_err.h"
typedef enum { WIFI_SECOND_CHAN_NONE = 0 } wifi_second_chan_t;
typedef enum { WIFI_IF_STA = 0, WIFI_IF_AP = 1 } wifi_interface_t;
typedef enum { WIFI_PKT_MGMT, WIFI_PKT_DATA } wifi_promiscuous_pkt_type_t;
typedef struct { int8_t rssi; unsigned sig_len; } wifi_pkt_rx_ctrl_t;
typedef struct { wifi_pkt_rx_ctrl_t rx_ctrl; uint8_t payload[256]; } wifi_promiscuous_pkt_t;
typedef struct { uint32_t filter_mask; } wifi_promiscuous_filter_t;
#define WIFI_PROMIS_FILTER_MASK_MGMT 1
typedef struct { int dummy; } wifi_tx_info_t;
namespace mock { extern uint8_t radio_channel; }
inline esp_err_t esp_wifi_set_channel(uint8_t ch, wifi_second_chan_t) { mock::radio_channel = ch; return ESP_OK; }
inline esp_err_t esp_wifi_get_channel(uint8_t* p, wifi_second_chan_t* s) { *p = mock::radio_channel; *s = WIFI_SECOND_CHAN_NONE; return ESP_OK; }
inline esp_err_t esp_wifi_set_promiscuous(bool) { return ESP_OK; }
inline esp_err_t esp_wifi_set_promiscuous_filter(const wifi_promiscuous_filter_t*) { return ESP_OK; }
inline esp_err_t esp_wifi_set_promiscuous_rx_cb(void (*)(void*, wifi_promiscuous_pkt_type_t)) { return ESP_OK; }
