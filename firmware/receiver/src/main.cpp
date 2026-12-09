#include <Arduino.h>
#include <WiFi.h>
#include <esp_idf_version.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <string.h>

#include "key_hex.h"
#include "protocol.h"
#include "receiver_format.h"
#include "secrets.h"

// Receiver. Member A, T06.
// No decisions of its own, so a later Raspberry Pi with a radio can replace it.
// Accept ESP-NOW only from allow-listed MACs (encrypted peers). Add RSSI. Write one JSON
// line per packet at 115200 baud. Read command lines from serial, pack node_cmd_t, and
// send them to that node's MAC. Status lines carry "type":"receiver" or "cmd_status";
// the gateway may ignore them.

static const uint8_t NODE_MACS[NODE_COUNT][6] = {NODE1_MAC, NODE2_MAC};
static const char* const NODE_LMKS[NODE_COUNT] = {NODE1_LMK, NODE2_LMK};

namespace {

struct RxItem {
    node_msg_t msg;
    int8_t rssi;
    uint8_t index;
};

QueueHandle_t rx_queue = nullptr;
SemaphoreHandle_t send_done = nullptr;
volatile bool last_send_ok = false;
volatile int8_t sniffed_rssi[NODE_COUNT] = {0, 0};

volatile uint32_t rx_count = 0;
volatile uint32_t unknown_count = 0;
volatile uint32_t bad_len_count = 0;
volatile uint32_t queue_full_count = 0;
uint32_t id_mismatch_count = 0;
uint32_t tx_ok_count = 0;
uint32_t tx_fail_count = 0;
volatile bool unknown_pending = false;
uint8_t unknown_mac[6];

uint8_t own_mac[6];
volatile uint32_t not_for_us_count = 0;
volatile bool not_for_us_pending = false;
uint8_t not_for_us_src[6];
uint8_t not_for_us_dest[6];
char in_line[256];
size_t in_len = 0;
bool in_overflow = false;
uint32_t next_stats_ms = 60000;
uint32_t next_unknown_report_ms = 0;

int node_index(const uint8_t* mac) {
    for (int i = 0; i < NODE_COUNT; i++) {
        if (memcmp(mac, NODE_MACS[i], 6) == 0) {
            return i;
        }
    }
    return -1;
}

bool mac_is_zero(const uint8_t* mac) {
    for (int i = 0; i < 6; i++) {
        if (mac[i] != 0) {
            return false;
        }
    }
    return true;
}

void on_packet(const uint8_t* mac, const uint8_t* dest, const uint8_t* data, int len, int rssi) {
    const int idx = node_index(mac);
    // Only frames from an unknown sender are dropped as not for us. On IDF 5.4 des_addr
    // did not always match our MAC for frames the nodes sent to us.
    if (idx < 0 && dest != nullptr && memcmp(dest, own_mac, 6) != 0) {
        not_for_us_count++;  // dest is null on ESP-IDF 4.4
        memcpy(not_for_us_src, mac, 6);
        memcpy(not_for_us_dest, dest, 6);
        not_for_us_pending = true;
        return;
    }
    if (idx < 0) {
        unknown_count++;
        memcpy(unknown_mac, mac, 6);
        unknown_pending = true;
        return;
    }
    if (len != static_cast<int>(sizeof(node_msg_t))) {
        bad_len_count++;
        return;
    }
    RxItem item;
    memcpy(&item.msg, data, sizeof(item.msg));
    item.rssi = static_cast<int8_t>(rssi);
    item.index = static_cast<uint8_t>(idx);
    rx_count++;
    if (xQueueSend(rx_queue, &item, 0) != pdTRUE) {
        queue_full_count++;
    }
}

void on_sent(esp_now_send_status_t status) {
    last_send_ok = status == ESP_NOW_SEND_SUCCESS;
    xSemaphoreGive(send_done);
}

#if ESP_IDF_VERSION_MAJOR >= 5
void recv_cb(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
    const int rssi = info->rx_ctrl != nullptr ? info->rx_ctrl->rssi : 0;
    on_packet(info->src_addr, info->des_addr, data, len, rssi);
}
#else
// ESP-IDF 4.4 does not pass RSSI to the ESP-NOW callback. A promiscuous sniffer on
// management frames records the RSSI of the last action frame from each node.
void sniffer(void* buf, wifi_promiscuous_pkt_type_t type) {
    if (type != WIFI_PKT_MGMT) {
        return;
    }
    const wifi_promiscuous_pkt_t* pkt = static_cast<const wifi_promiscuous_pkt_t*>(buf);
    if (pkt->rx_ctrl.sig_len < 24 || (pkt->payload[0] & 0xFC) != 0xD0) {
        return;  // not an action frame (ESP-NOW uses vendor action frames)
    }
    const int idx = node_index(pkt->payload + 10);  // addr2 = transmitter
    if (idx >= 0) {
        sniffed_rssi[idx] = static_cast<int8_t>(pkt->rx_ctrl.rssi);
    }
}

void recv_cb(const uint8_t* mac, const uint8_t* data, int len) {
    const int idx = node_index(mac);
    on_packet(mac, nullptr, data, len, idx >= 0 ? sniffed_rssi[idx] : 0);
}
#endif

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
void send_cb(const wifi_tx_info_t* info, esp_now_send_status_t status) {
    (void)info;
    on_sent(status);
}
#else
void send_cb(const uint8_t* mac, esp_now_send_status_t status) {
    (void)mac;
    on_sent(status);
}
#endif

void print_mac(const uint8_t* mac, char* out, size_t n) {
    snprintf(out, n, "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4],
             mac[5]);
}

bool send_command(const node_cmd_t& cmd, uint8_t* attempts_out) {
    const uint8_t* mac = NODE_MACS[cmd.node_id - 1];
    for (uint8_t attempt = 0; attempt <= 3; attempt++) {
        *attempts_out = attempt + 1;
        if (attempt > 0) {
            delay(5 + 10 * attempt);
        }
        xSemaphoreTake(send_done, 0);
        last_send_ok = false;
        if (esp_now_send(mac, reinterpret_cast<const uint8_t*>(&cmd), sizeof(cmd)) != ESP_OK) {
            continue;
        }
        if (xSemaphoreTake(send_done, pdMS_TO_TICKS(100)) == pdTRUE && last_send_ok) {
            tx_ok_count++;
            return true;
        }
    }
    tx_fail_count++;
    return false;
}

void handle_command_line(const char* line) {
    node_cmd_t cmd;
    const CmdParse result = parse_command_line(line, &cmd);
    if (result != CmdParse::Ok) {
        Serial.printf("{\"type\":\"cmd_status\",\"delivered\":false,\"error\":\"%s\"}\n",
                      cmd_parse_error_name(result));
        return;
    }
    uint8_t attempts = 0;
    const bool delivered = send_command(cmd, &attempts);
    // "delivered" = the node's radio acknowledged the frame. The application ack
    // ({"type":"ack"}) follows from the node once it has applied the command.
    Serial.printf("{\"type\":\"cmd_status\",\"node_id\":%u,\"cmd_seq\":%lu,\"delivered\":%s,"
                  "\"attempts\":%u}\n",
                  cmd.node_id, static_cast<unsigned long>(cmd.cmd_seq),
                  delivered ? "true" : "false", attempts);
}

void read_serial() {
    while (Serial.available() > 0) {
        const char c = static_cast<char>(Serial.read());
        if (c == '\r') {
            continue;
        }
        if (c == '\n') {
            in_line[in_len] = '\0';
            if (!in_overflow && in_len > 0) {
                handle_command_line(in_line);
            } else if (in_overflow) {
                Serial.println("{\"type\":\"cmd_status\",\"delivered\":false,\"error\":\"line_too_long\"}");
            }
            in_len = 0;
            in_overflow = false;
        } else if (in_len + 1 < sizeof(in_line)) {
            in_line[in_len++] = c;
        } else {
            in_overflow = true;
        }
    }
}

void print_boot_line() {
    char mac[18];
    uint8_t own[6];
    WiFi.macAddress(own);
    print_mac(own, mac, sizeof(mac));
    Serial.printf("{\"type\":\"receiver\",\"event\":\"boot\",\"mac\":\"%s\",\"channel\":%d,"
                  "\"idf\":\"%d.%d\"}\n",
                  mac, WIFI_CHANNEL, ESP_IDF_VERSION_MAJOR, ESP_IDF_VERSION_MINOR);
}

}  // namespace

void setup() {
    Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
    Serial.setTxTimeoutMs(20);  // drop output if no program reads the port
#endif
    delay(300);
    static_assert(sizeof(ESPNOW_PMK) - 1 == KEY_HEX_LEN, "ESPNOW_PMK must be 32 hex characters");
    static_assert(sizeof(NODE1_LMK) - 1 == KEY_HEX_LEN, "NODE1_LMK must be 32 hex characters");
    static_assert(sizeof(NODE2_LMK) - 1 == KEY_HEX_LEN, "NODE2_LMK must be 32 hex characters");
    uint8_t pmk[ESP_NOW_KEY_LEN];
    if (!decode_hex_key(ESPNOW_PMK, pmk)) {
        Serial.println("{\"type\":\"receiver\",\"event\":\"error\",\"error\":\"ESPNOW_PMK is not 32 hex characters\"}");
        return;
    }

    rx_queue = xQueueCreate(32, sizeof(RxItem));
    send_done = xSemaphoreCreateBinary();

    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    WiFi.setSleep(false);
    WiFi.macAddress(own_mac);
    esp_wifi_set_promiscuous(true);
    esp_wifi_set_channel(WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);
#if ESP_IDF_VERSION_MAJOR >= 5
    esp_wifi_set_promiscuous(false);
#else
    wifi_promiscuous_filter_t filter;
    filter.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT;
    esp_wifi_set_promiscuous_filter(&filter);
    esp_wifi_set_promiscuous_rx_cb(sniffer);  // stays on for RSSI
#endif

    if (esp_now_init() != ESP_OK) {
        Serial.println("{\"type\":\"receiver\",\"event\":\"error\",\"error\":\"esp_now_init\"}");
        return;
    }
    esp_now_set_pmk(pmk);
    esp_now_register_recv_cb(recv_cb);
    esp_now_register_send_cb(send_cb);

    for (int i = 0; i < NODE_COUNT; i++) {
        char mac[18];
        print_mac(NODE_MACS[i], mac, sizeof(mac));
        if (mac_is_zero(NODE_MACS[i])) {
            Serial.printf("{\"type\":\"receiver\",\"event\":\"warning\",\"node_id\":%d,"
                          "\"error\":\"MAC not set in secrets.h\"}\n", i + 1);
            continue;
        }
        esp_now_peer_info_t peer;
        memset(&peer, 0, sizeof(peer));
        memcpy(peer.peer_addr, NODE_MACS[i], 6);
        peer.channel = 0;
        peer.ifidx = WIFI_IF_STA;
        peer.encrypt = true;
        if (!decode_hex_key(NODE_LMKS[i], peer.lmk)) {
            Serial.printf("{\"type\":\"receiver\",\"event\":\"error\",\"node_id\":%d,"
                          "\"error\":\"LMK is not 32 hex characters\"}\n", i + 1);
            continue;
        }
        const esp_err_t err = esp_now_add_peer(&peer);
        Serial.printf("{\"type\":\"receiver\",\"event\":\"peer\",\"node_id\":%d,\"mac\":\"%s\","
                      "\"ok\":%s}\n", i + 1, mac, err == ESP_OK ? "true" : "false");
    }
    print_boot_line();
}

void loop() {
    RxItem item;
    char out[256];
    while (xQueueReceive(rx_queue, &item, 0) == pdTRUE) {
        if (item.msg.node_id != item.index + 1) {
            id_mismatch_count++;  // a node flashed with the wrong NODE_ID
            Serial.printf("{\"type\":\"receiver\",\"event\":\"warning\",\"error\":\"node_id %u "
                          "from the MAC of node %u\"}\n", item.msg.node_id, item.index + 1);
            continue;
        }
        if (format_uplink(item.msg, item.rssi, out, sizeof(out)) > 0) {
            Serial.println(out);
        }
    }

    read_serial();

    if (unknown_pending && static_cast<int32_t>(millis() - next_unknown_report_ms) >= 0) {
        unknown_pending = false;
        next_unknown_report_ms = millis() + 5000;  // at most one line per 5 s
        char mac[18];
        print_mac(unknown_mac, mac, sizeof(mac));
        Serial.printf("{\"type\":\"receiver\",\"event\":\"unknown_sender\",\"mac\":\"%s\"}\n", mac);
    }

    if (not_for_us_pending && static_cast<int32_t>(millis() - next_unknown_report_ms) >= 0) {
        not_for_us_pending = false;
        next_unknown_report_ms = millis() + 5000;
        char src[18];
        char dst[18];
        print_mac(not_for_us_src, src, sizeof(src));
        print_mac(not_for_us_dest, dst, sizeof(dst));
        Serial.printf("{\"type\":\"receiver\",\"event\":\"not_for_us\",\"mac\":\"%s\",\"dest\":\"%s\"}\n",
                      src, dst);
    }

    const uint32_t now = millis();
    if (static_cast<int32_t>(now - next_stats_ms) >= 0) {
        next_stats_ms = now + 60000;
        Serial.printf("{\"type\":\"receiver\",\"event\":\"stats\",\"rx\":%lu,\"unknown\":%lu,"
                      "\"bad_len\":%lu,\"queue_full\":%lu,\"id_mismatch\":%lu,\"tx_ok\":%lu,"
                      "\"tx_fail\":%lu,\"not_for_us\":%lu}\n",
                      static_cast<unsigned long>(rx_count), static_cast<unsigned long>(unknown_count),
                      static_cast<unsigned long>(bad_len_count),
                      static_cast<unsigned long>(queue_full_count),
                      static_cast<unsigned long>(id_mismatch_count),
                      static_cast<unsigned long>(tx_ok_count),
                      static_cast<unsigned long>(tx_fail_count),
                      static_cast<unsigned long>(not_for_us_count));
    }
    delay(1);
}
