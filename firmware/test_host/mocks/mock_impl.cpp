// Definitions for the host mocks. Test-only.
#include <map>
#include "Arduino.h"
#include "HTTPClient.h"
#include "Preferences.h"
#include "Update.h"
#include "WiFi.h"
#include "Wire.h"
#include "esp_now.h"
#include "esp_ota_ops.h"

namespace mock {
uint32_t now_ms = 0;
int pin_level[64];
int pin_out[64];
void (*isr[64])();
std::string serial_out, serial_in;
bool echo = false;
bool i2c_present = true;
float sht_temp = 4.0f, sht_hum = 60.0f;
bool sht_busy = false, sht_bad_crc = false;
std::map<std::string, std::map<std::string, std::string>> nvs;
uint8_t radio_channel = 1;
bool wifi_connected = false;
uint8_t router_channel = 6;
std::vector<Sent> espnow_sent;
int espnow_fail_next = 0;
esp_now_send_cb_t send_cb = nullptr;
esp_now_recv_cb_t recv_cb = nullptr;
std::vector<esp_now_peer_info_t> peers;
std::string http_last_url, http_last_post, http_attr_body;
std::vector<std::string> http_posts, http_urls;
std::vector<uint8_t> http_firmware;
size_t http_stream_pos = 0;
int http_code = 200;
std::vector<uint8_t> flash_written;
bool update_ended = false, update_aborted = false;
esp_partition_t part_ota0 = {"ota_0"}, part_ota1 = {"ota_1"};
const esp_partition_t* running_part = &part_ota0;
esp_ota_img_states_t running_state = ESP_OTA_IMG_VALID;
const esp_partition_t* boot_part_set = nullptr;
bool marked_valid = false, marked_invalid = false;

void espnow_deliver(const uint8_t* mac, const void* data, int len, int rssi, const uint8_t* dest) {
#if ESP_IDF_VERSION_MAJOR >= 5
    static uint8_t own[6];
    WiFi.macAddress(own);  // default: addressed to this board
    wifi_pkt_rx_ctrl_t ctrl{static_cast<int8_t>(rssi), 0};
    esp_now_recv_info_t info{const_cast<uint8_t*>(mac), const_cast<uint8_t*>(dest ? dest : own), &ctrl};
    recv_cb(&info, static_cast<const uint8_t*>(data), len);
#else
    (void)rssi;
    (void)dest;
    recv_cb(mac, static_cast<const uint8_t*>(data), len);
#endif
}
}  // namespace mock

SerialClass Serial;
EspClass ESP;
TwoWire Wire;
WiFiClass WiFi;
UpdateClass Update;

static uint8_t crc8(const uint8_t* d, int n) {
    uint8_t c = 0xFF;
    for (int i = 0; i < n; i++) { c ^= d[i]; for (int b = 0; b < 8; b++) c = (c & 0x80) ? (c << 1) ^ 0x31 : (c << 1); }
    return c;
}

uint8_t TwoWire::endTransmission() {
    if (!mock::i2c_present) return 2;
    last_cmd_ = tx_;
    return 0;
}

int TwoWire::requestFrom(int, int n) {
    if (!mock::i2c_present) return 0;
    rx_.clear();
    if (last_cmd_.size() == 2 && last_cmd_[0] == 0xF3 && last_cmd_[1] == 0x2D) {
        uint8_t r[3] = {0x00, 0x10, 0};  // status after reset
        r[2] = crc8(r, 2);
        for (uint8_t b : r) rx_.push_back(b);
    } else if (last_cmd_.size() == 2 && last_cmd_[0] == 0x24) {
        if (mock::sht_busy) return 0;  // NACK while measuring
        uint16_t t = static_cast<uint16_t>((mock::sht_temp + 45.0f) / 175.0f * 65535.0f + 0.5f);
        uint16_t h = static_cast<uint16_t>(mock::sht_hum / 100.0f * 65535.0f + 0.5f);
        uint8_t r[6] = {static_cast<uint8_t>(t >> 8), static_cast<uint8_t>(t), 0,
                        static_cast<uint8_t>(h >> 8), static_cast<uint8_t>(h), 0};
        r[2] = crc8(r, 2);
        r[5] = crc8(r + 3, 2) ^ (mock::sht_bad_crc ? 0x55 : 0);
        for (uint8_t b : r) rx_.push_back(b);
    } else {
        for (int i = 0; i < n; i++) rx_.push_back(0);
    }
    return static_cast<int>(rx_.size()) == n ? n : 0;
}

size_t WiFiClient::available() {
    return mock::http_firmware.size() - mock::http_stream_pos;
}
int WiFiClient::readBytes(uint8_t* buf, size_t n) {
    size_t left = available();
    if (n > left) n = left;
    memcpy(buf, mock::http_firmware.data() + mock::http_stream_pos, n);
    mock::http_stream_pos += n;
    return static_cast<int>(n);
}

esp_err_t esp_now_init() { return ESP_OK; }
esp_err_t esp_now_set_pmk(const uint8_t*) { return ESP_OK; }
esp_err_t esp_now_register_send_cb(esp_now_send_cb_t cb) { mock::send_cb = cb; return ESP_OK; }
esp_err_t esp_now_register_recv_cb(esp_now_recv_cb_t cb) { mock::recv_cb = cb; return ESP_OK; }
esp_err_t esp_now_add_peer(const esp_now_peer_info_t* p) { mock::peers.push_back(*p); return ESP_OK; }
esp_err_t esp_now_send(const uint8_t* mac, const uint8_t* data, size_t len) {
    mock::Sent s;
    memcpy(s.mac, mac, 6);
    s.data.assign(data, data + len);
    const bool ok = mock::espnow_fail_next <= 0;
    if (!ok) mock::espnow_fail_next--;
    if (ok) mock::espnow_sent.push_back(s);
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
    wifi_tx_info_t info{};
    mock::send_cb(&info, ok ? ESP_NOW_SEND_SUCCESS : ESP_NOW_SEND_FAIL);
#else
    mock::send_cb(mac, ok ? ESP_NOW_SEND_SUCCESS : ESP_NOW_SEND_FAIL);
#endif
    return ESP_OK;
}

const esp_partition_t* esp_ota_get_running_partition() { return mock::running_part; }
esp_err_t esp_ota_get_state_partition(const esp_partition_t*, esp_ota_img_states_t* s) { *s = mock::running_state; return ESP_OK; }
esp_err_t esp_ota_mark_app_valid_cancel_rollback() { mock::marked_valid = true; return ESP_OK; }
esp_err_t esp_ota_mark_app_invalid_rollback_and_reboot() { mock::marked_invalid = true; throw mock::Restart(); }
const esp_partition_t* esp_partition_find_first(esp_partition_type_t, esp_partition_subtype_t, const char* label) {
    if (label == nullptr) return nullptr;
    if (strcmp(label, "ota_0") == 0) return &mock::part_ota0;
    if (strcmp(label, "ota_1") == 0) return &mock::part_ota1;
    return nullptr;
}
esp_err_t esp_ota_set_boot_partition(const esp_partition_t* p) { mock::boot_part_set = p; return ESP_OK; }
