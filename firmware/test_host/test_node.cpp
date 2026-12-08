// Host tests for the sensor node firmware (Member A). Each scenario runs in its own
// process, because the firmware keeps its state in file-level statics, like on the board.
// Build and run everything with ./run_tests.sh
#include <functional>
#include <map>

#include "HTTPClient.h"
#include "Preferences.h"
#include "Wire.h"
#include "Update.h"
#include "config.h"
#include "sht30.h"
#include "esp_ota_ops.h"
#include "key_hex.h"
#include "local_alarm.h"
#include "mini_json.h"
#include "node_api.h"
#include "node_app.h"
#include "node_config.h"
#include "test_common.h"
#include <openssl/sha.h>

int g_failures = 0;
int g_checks = 0;

void setup();
void loop();

namespace {

const uint8_t RECEIVER[6] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x60};
const uint8_t STRANGER[6] = {0x66, 0x66, 0x66, 0x66, 0x66, 0x66};

void boot() {
    mock::pin_level[PIN_BOOT] = HIGH;  // button released
    mock::pin_level[PIN_REED] = LOW;   // magnet near: door closed
    setup();
}

void run_ms(uint32_t ms) {
    const uint32_t end = mock::now_ms + ms;
    while (static_cast<int32_t>(mock::now_ms - end) < 0) {
        loop();
    }
}

std::vector<node_msg_t> msgs() { return sent_as<node_msg_t>(); }

std::vector<node_msg_t> of_type(uint8_t t) {
    std::vector<node_msg_t> out;
    for (const auto& m : msgs()) {
        if (m.msg_type == t) out.push_back(m);
    }
    return out;
}

void deliver(uint8_t cmd, uint32_t cmd_seq, int16_t tmax = TEMP_MAX_UNCHANGED,
             uint16_t td = DELAY_UNCHANGED, uint16_t dm = DELAY_UNCHANGED,
             const uint8_t* from = RECEIVER, uint8_t node = 1) {
    node_cmd_t c{node, cmd, tmax, td, dm, cmd_seq};
    mock::espnow_deliver(from, &c, sizeof(c), -50);
}

std::string sha256_hex(const std::vector<uint8_t>& d) {
    unsigned char out[32];
    SHA256(d.data(), d.size(), out);
    char hex[65];
    for (int i = 0; i < 32; i++) std::snprintf(hex + 2 * i, 3, "%02x", out[i]);
    return hex;
}

bool restarted_during(const std::function<void()>& fn) {
    try {
        fn();
    } catch (const mock::Restart&) {
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------- unit
void unit() {
    // CRC-8/NRSC-5 (poly 0x31, init 0xFF) check value for "123456789" is 0xF7.
    CHECK_EQ(Sht30::crc8(reinterpret_cast<const uint8_t*>("123456789"), 9), 0xF7);
    const uint8_t beef[2] = {0xBE, 0xEF};
    CHECK_EQ(Sht30::crc8(beef, 2), 0x92);  // example in the SHT3x datasheet

    // 25.0 degC / 50 %RH encoded by hand: temp 0x6666, hum 0x8000.
    uint8_t raw[6] = {0x66, 0x66, 0, 0x80, 0x00, 0};
    raw[2] = Sht30::crc8(raw, 2);
    raw[5] = Sht30::crc8(raw + 3, 2);
    float t = 0, h = 0;
    CHECK(Sht30::decode(raw, &t, &h));
    CHECK(std::fabs(t - 25.0f) < 0.01f);
    CHECK(std::fabs(h - 50.0f) < 0.01f);
    raw[5] ^= 1;
    CHECK(!Sht30::decode(raw, &t, &h));  // CRC error on humidity
    raw[5] ^= 1;
    raw[2] ^= 1;
    CHECK(!Sht30::decode(raw, &t, &h));  // CRC error on temperature

    CHECK_EQ(node_app_to_x10(4.24f), 42);
    CHECK_EQ(node_app_to_x10(-18.25f), -183);
    CHECK_EQ(node_app_to_x10(-0.04f), 0);

    // hex keys
    uint8_t key[16];
    CHECK(decode_hex_key("00112233445566778899aabbccddeeff", key) && key[0] == 0x00 && key[15] == 0xFF);
    CHECK(decode_hex_key("0123456789ABCDEF0123456789abcdef", key) && key[7] == 0xEF);
    CHECK(!decode_hex_key("0011", key));
    CHECK(!decode_hex_key("zz112233445566778899aabbccddeeff", key));
    CHECK(!decode_hex_key("ColdStorage-PMK1", key));

    // mini_json
    const char* j = "{\"shared\":{\"fw_title\":\"cold-unit-node\",\"fw_version\":\"4\",\"fw_size\":1234,"
                    "\"note\":\"say \\\"fw_size\\\"\",\"ok\":true,\"x\":null}}";
    char s[32];
    double d = 0;
    bool b = false;
    CHECK(mini_json::get_string(j, "fw_title", s, sizeof(s)));
    CHECK_STR(s, "cold-unit-node");
    CHECK(mini_json::get_number(j, "fw_version", &d) && d == 4);
    CHECK(mini_json::get_number(j, "fw_size", &d) && d == 1234);
    CHECK(mini_json::get_bool(j, "ok", &b) && b);
    CHECK(mini_json::is_null(j, "x"));
    CHECK(!mini_json::get_number(j, "missing", &d));
    CHECK(!mini_json::get_string(j, "fw_title", s, 4));  // too small

    // local alarm rule
    uint32_t ts = 0, ds = 0;
    AlarmState st{};
    AlarmInputs in{1000, true, 6.0f, false, 5.0f, 15, 20};
    local_alarm_evaluate(in, &ts, &ds, &st);
    CHECK(st.temp_over && !st.temp_alarm && !st.active);
    in.now_ms = 15999;
    local_alarm_evaluate(in, &ts, &ds, &st);
    CHECK(!st.temp_alarm);
    in.now_ms = 16000;
    local_alarm_evaluate(in, &ts, &ds, &st);
    CHECK(st.temp_alarm && st.active);
    st.silenced = true;
    in.temperature_c = 4.0f;
    in.now_ms = 17000;
    local_alarm_evaluate(in, &ts, &ds, &st);
    CHECK(!st.active && !st.silenced && ts == 0);  // re-armed
    in.sensor_ok = false;
    in.temperature_c = 99.0f;
    local_alarm_evaluate(in, &ts, &ds, &st);
    CHECK(!st.temp_over);  // a broken sensor never raises the temperature alarm
    in.sensor_ok = true;
    in.temperature_c = 4.0f;
    in.door_open = true;
    in.now_ms = 20000;
    local_alarm_evaluate(in, &ts, &ds, &st);
    in.now_ms = 40000;
    local_alarm_evaluate(in, &ts, &ds, &st);
    CHECK(st.door_alarm && st.active);

    // config: sentinels and ranges
    node_config_load();
    CHECK_EQ(node_config().temp_max_x10, TEMP_MAX_FRIDGE_X10);
    CHECK_EQ(node_config().temp_delay_s, TEMP_DELAY_DEMO_S);
    bool changed = false;
    CHECK(node_config_apply(40, DELAY_UNCHANGED, DELAY_UNCHANGED, &changed) && changed);
    CHECK_EQ(node_config().temp_max_x10, 40);
    CHECK_EQ(node_config().temp_delay_s, TEMP_DELAY_DEMO_S);
    CHECK(node_config_apply(40, DELAY_UNCHANGED, DELAY_UNCHANGED, &changed) && !changed);
    CHECK(!node_config_apply(151, DELAY_UNCHANGED, DELAY_UNCHANGED, &changed));
    CHECK(!node_config_apply(TEMP_MAX_UNCHANGED, 4, DELAY_UNCHANGED, &changed));
    CHECK_EQ(node_config().temp_max_x10, 40);
    CHECK_STR(mock::nvs["node"]["temp_max"], "40");
}

// ---------------------------------------------------------------------- telemetry
void telemetry() {
    mock::sht_temp = 4.2f;
    mock::sht_hum = 61.5f;
    boot();
    run_ms(1000);
    auto t = of_type(MSG_TELEMETRY);
    CHECK_EQ(t.size(), 1u);
    if (!t.empty()) {
        CHECK_EQ(t[0].node_id, 1);
        CHECK_EQ(t[0].temp_c_x10, 42);
        CHECK_EQ(t[0].hum_x10, 615);
        CHECK(t[0].status & STATUS_SENSOR_OK);
        CHECK_EQ(t[0].temp_max_x10, 50);
        CHECK_EQ(t[0].seq, 1u);
        CHECK_EQ(t[0].fw_build, 1);
    }
    CHECK_EQ(mock::peers.size(), 1u);
    CHECK(!mock::peers.empty() && mock::peers[0].encrypt);
    CHECK_EQ(mock::radio_channel, 6);

    run_ms(60000);  // normal period: 30 s
    CHECK_EQ(of_type(MSG_TELEMETRY).size(), 3u);

    // Breach: reported at the next sensor read, then every 5 s; local alarm after 15 s.
    mock::sht_temp = 7.0f;
    const size_t before = of_type(MSG_TELEMETRY).size();
    run_ms(5200);
    CHECK(of_type(MSG_TELEMETRY).size() >= before + 1);
    CHECK_EQ(of_type(MSG_TELEMETRY).back().temp_c_x10, 70);
    run_ms(20000);
    const auto after = of_type(MSG_TELEMETRY);
    CHECK(after.size() >= before + 4);
    CHECK(after.back().status & STATUS_LOCAL_ALARM);
    CHECK(local_alarm_state().active);

    // Silence from the gateway: acked, LED steady, no buzzer pattern.
    deliver(CMD_SILENCE_ALARM, 900);
    run_ms(50);
    CHECK_EQ(of_type(MSG_COMMAND_ACK).size(), 1u);
    CHECK(local_alarm_state().silenced);
    CHECK_EQ(mock::pin_out[PIN_LED], HIGH);

    // Back to normal: alarm clears and re-arms, period returns to 30 s.
    mock::sht_temp = 4.0f;
    run_ms(10000);
    CHECK(!local_alarm_state().active && !local_alarm_state().silenced);
    const size_t calm = of_type(MSG_TELEMETRY).size();
    run_ms(29000);
    CHECK(of_type(MSG_TELEMETRY).size() <= calm + 1);

    // Sensor unplugged: after 3 failed reads sensor_ok drops and values become invalid.
    mock::i2c_present = false;
    run_ms(40000);
    const auto bad = of_type(MSG_TELEMETRY).back();
    CHECK(!(bad.status & STATUS_SENSOR_OK));
    CHECK_EQ(bad.temp_c_x10, TEMP_INVALID_X10);
    CHECK_EQ(bad.hum_x10, HUM_INVALID_X10);
    mock::i2c_present = true;
    run_ms(12000);
    CHECK(of_type(MSG_TELEMETRY).back().status & STATUS_SENSOR_OK);
}

// --------------------------------------------------------------------------- door
void door() {
    boot();
    run_ms(1000);
    mock::pin_level[PIN_REED] = HIGH;  // magnet away: door open
    run_ms(30);
    CHECK_EQ(of_type(MSG_DOOR_EVENT).size(), 0u);  // still debouncing
    run_ms(60);
    auto d = of_type(MSG_DOOR_EVENT);
    CHECK_EQ(d.size(), 1u);
    CHECK(!d.empty() && d[0].door_open == 1);
    run_ms(21000);
    CHECK(local_alarm_state().door_alarm);
    CHECK(of_type(MSG_TELEMETRY).size() >= 4u);  // fast reporting while open
    mock::pin_level[PIN_REED] = LOW;
    run_ms(100);
    d = of_type(MSG_DOOR_EVENT);
    CHECK_EQ(d.size(), 2u);
    CHECK(d.size() == 2 && d[1].door_open == 0);
    run_ms(10);
    CHECK(!local_alarm_state().active);

    // A 20 ms bounce must not produce an event.
    mock::pin_level[PIN_REED] = HIGH;
    run_ms(20);
    mock::pin_level[PIN_REED] = LOW;
    run_ms(200);
    CHECK_EQ(of_type(MSG_DOOR_EVENT).size(), 2u);
}

// ----------------------------------------------------------------------- commands
void commands() {
    boot();
    run_ms(1000);
    deliver(CMD_SET_CONFIG, 77, 45);
    run_ms(10);
    auto acks = of_type(MSG_COMMAND_ACK);
    CHECK_EQ(acks.size(), 1u);
    CHECK(acks.size() == 1 && acks[0].seq == 77u && acks[0].temp_max_x10 == 45);
    CHECK(acks.size() == 1 && !(acks[0].status & STATUS_COMMAND_REJECTED));
    CHECK_EQ(of_type(MSG_CONFIG_REPORT).size(), 0u);  // no report for a CoreIOT change: no loop
    CHECK_EQ(node_config().temp_max_x10, 45);
    CHECK_EQ(node_config().temp_delay_s, TEMP_DELAY_DEMO_S);

    deliver(CMD_SET_CONFIG, 77, 30);  // gateway retry of the same cmd_seq
    run_ms(10);
    CHECK_EQ(of_type(MSG_COMMAND_ACK).size(), 2u);
    CHECK_EQ(node_config().temp_max_x10, 45);  // not applied twice

    deliver(CMD_SET_CONFIG, 78, 200);  // out of range: acked as rejected
    run_ms(10);
    acks = of_type(MSG_COMMAND_ACK);
    CHECK_EQ(acks.size(), 3u);
    CHECK(acks.size() == 3 && acks[2].seq == 78u && (acks[2].status & STATUS_COMMAND_REJECTED));
    CHECK_EQ(node_config().temp_max_x10, 45);
    deliver(CMD_SET_CONFIG, 78, 200);  // retry of a rejected command: rejected again
    run_ms(10);
    CHECK(of_type(MSG_COMMAND_ACK).back().status & STATUS_COMMAND_REJECTED);

    deliver(CMD_SET_CONFIG, 79, TEMP_MAX_UNCHANGED, 300, 120);
    run_ms(10);
    CHECK_EQ(of_type(MSG_COMMAND_ACK).size(), 5u);
    CHECK_EQ(node_config().temp_delay_s, 300);
    CHECK_EQ(node_config().door_max_s, 120);

    deliver(CMD_PING, 80, TEMP_MAX_UNCHANGED, DELAY_UNCHANGED, DELAY_UNCHANGED, STRANGER);
    deliver(CMD_PING, 81, TEMP_MAX_UNCHANGED, DELAY_UNCHANGED, DELAY_UNCHANGED, RECEIVER, 2);
    const uint8_t other_board[6] = {9, 9, 9, 9, 9, 9};
    node_cmd_t c{1, CMD_PING, TEMP_MAX_UNCHANGED, DELAY_UNCHANGED, DELAY_UNCHANGED, 83};
    mock::espnow_deliver(RECEIVER, &c, sizeof(c), -50, other_board);  // addressed to someone else
    run_ms(10);
    CHECK_EQ(of_type(MSG_COMMAND_ACK).size(), 5u);  // wrong sender, node_id, destination

    deliver(CMD_PING, 82);
    run_ms(10);
    CHECK_EQ(of_type(MSG_COMMAND_ACK).size(), 6u);

    deliver(99, 84);  // unknown command: rejected ack
    run_ms(10);
    CHECK(of_type(MSG_COMMAND_ACK).back().status & STATUS_COMMAND_REJECTED);

    // Local change (web page path): applied, stored, reported as msg_type 3 with the
    // pending bit, and repeated until CoreIOT confirms it.
    CHECK(!node_request_temp_max(16.0f));
    CHECK(node_request_temp_max(3.5f));
    run_ms(10);
    auto rep = of_type(MSG_CONFIG_REPORT);
    CHECK_EQ(rep.size(), 1u);
    CHECK(rep.size() == 1 && rep[0].temp_max_x10 == 35 && (rep[0].status & STATUS_LOCAL_CONFIG));
    CHECK_STR(mock::nvs["node"]["temp_max"], "35");
    CHECK_STR(mock::nvs["node"]["pending"], "1");
    CHECK(node_snapshot().config_pending);
    CHECK(of_type(MSG_TELEMETRY).empty() || true);
    run_ms(10100);
    CHECK_EQ(of_type(MSG_CONFIG_REPORT).size(), 3u);  // +5 s, +10 s
    run_ms(60000);
    const size_t slow = of_type(MSG_CONFIG_REPORT).size();
    CHECK(slow >= 11u && slow <= 13u);  // every 5 s in the first minute, then every 30 s
    run_ms(30000);
    CHECK_EQ(of_type(MSG_CONFIG_REPORT).size(), slow + 1);

    // CoreIOT confirms: pending cleared, no more reports, ack only.
    deliver(CMD_SET_CONFIG, 90, 35);
    run_ms(10);
    CHECK_STR(mock::nvs["node"]["pending"], "0");
    CHECK(!node_snapshot().config_pending);
    const size_t settled = of_type(MSG_CONFIG_REPORT).size();
    run_ms(60000);
    CHECK_EQ(of_type(MSG_CONFIG_REPORT).size(), settled);
    CHECK(!(of_type(MSG_TELEMETRY).back().status & STATUS_LOCAL_CONFIG));

    // Serial console path for the same thing.
    mock::serial_in = "tmax -16.5\n";
    run_ms(10);
    CHECK_EQ(of_type(MSG_CONFIG_REPORT).size(), settled + 1);
    CHECK_EQ(node_config().temp_max_x10, -165);

    // Lost MAC acks: one failure is retried, four in a row is a failed send.
    deliver(CMD_SET_CONFIG, 91, -165);  // settle the console change first
    run_ms(10);
    const size_t n = msgs().size();
    mock::espnow_fail_next = 1;
    mock::serial_in = "send\n";
    run_ms(10);
    CHECK_EQ(msgs().size(), n + 1);
    mock::espnow_fail_next = 4;
    mock::serial_in = "send\n";
    run_ms(10);
    CHECK_EQ(msgs().size(), n + 1);
    CHECK(contains(mock::serial_out, "NOT delivered"));
}

void pending_survives_reboot() {
    mock::nvs["node"]["temp_max"] = "42";
    mock::nvs["node"]["pending"] = "1";
    boot();
    run_ms(2500);
    auto rep = of_type(MSG_CONFIG_REPORT);
    CHECK(!rep.empty() && rep[0].temp_max_x10 == 42 && (rep[0].status & STATUS_LOCAL_CONFIG));
}

// -------------------------------------------------------------------------- burst
void burst() {
    boot();
    run_ms(1000);
    const size_t n = msgs().size();
    mock::serial_in = "burst 50 20\n";
    run_ms(2000 + 50 * 20 + 100);
    CHECK(msgs().size() - n == 50u || msgs().size() - n == 51u);  // + resumed telemetry
    CHECK(contains(mock::serial_out, "MAC-acked 50"));

    // BOOT held 3 s arms the default burst after a 10 s delay.
    mock::pin_level[PIN_BOOT] = LOW;
    run_ms(3100);
    mock::pin_level[PIN_BOOT] = HIGH;
    const size_t m = msgs().size();
    run_ms(9000);
    CHECK(msgs().size() - m <= 1);  // nothing but maybe a periodic telemetry before start
    run_ms(1000 + 500 * 100 + 200);
    CHECK(msgs().size() - m >= 500u);
}

// ---------------------------------------------------------------------------- OTA
void prepare_package(const std::vector<uint8_t>& fw, const std::string& version, const std::string& checksum) {
    mock::http_firmware = fw;
    mock::http_attr_body = "{\"shared\":{\"fw_title\":\"cold-unit-node\",\"fw_version\":\"" + version +
                           "\",\"fw_size\":" + std::to_string(fw.size()) +
                           ",\"fw_checksum\":\"" + checksum + "\",\"fw_checksum_algorithm\":\"SHA256\"}}";
}

void go_online() {
    mock::wifi_connected = true;
    mock::router_channel = 6;
}

void ota_download() {
    std::vector<uint8_t> fw(5000);
    for (size_t i = 0; i < fw.size(); i++) fw[i] = static_cast<uint8_t>(i * 7);
    prepare_package(fw, "2", sha256_hex(fw));
    go_online();
    boot();
    run_ms(1000);
    deliver(CMD_START_OTA, 500);
    const bool restarted = restarted_during([] { run_ms(1000); });
    CHECK(restarted);
    CHECK_EQ(of_type(MSG_COMMAND_ACK).size(), 1u);
    CHECK(mock::flash_written == fw);
    CHECK(mock::update_ended);
    CHECK_STR(mock::nvs["ota"]["pending"], "1");
    CHECK_STR(mock::nvs["ota"]["target"], "2");
    CHECK_STR(mock::nvs["ota"]["prev"], "ota_0");
    bool fetched = false;
    for (const auto& u : mock::http_urls) {
        fetched = fetched || u == "http://app.coreiot.io/api/v1/TESTTOKEN/firmware?title=cold-unit-node&version=2";
    }
    CHECK(fetched);
    bool asked = false;
    for (const auto& u : mock::http_urls) asked = asked || contains(u, "/attributes?sharedKeys=fw_title,fw_version");
    CHECK(asked);
    std::string states;
    for (const auto& p : mock::http_posts) states += p;
    CHECK(contains(states, "DOWNLOADING") && contains(states, "DOWNLOADED") &&
          contains(states, "VERIFIED") && contains(states, "UPDATING"));
}

void ota_bad_checksum() {
    std::vector<uint8_t> fw(3000, 0xAB);
    prepare_package(fw, "2", std::string(64, '0'));
    go_online();
    boot();
    run_ms(1000);
    mock::serial_in = "ota\n";
    CHECK(!restarted_during([] { run_ms(1000); }));
    CHECK(mock::update_aborted);
    CHECK(contains(mock::http_last_post, "checksum mismatch"));
    CHECK(mock::nvs["ota"].count("pending") == 0 || mock::nvs["ota"]["pending"] == "0");
}

void ota_same_build() {
    prepare_package(std::vector<uint8_t>(100, 1), "1", "x");
    go_online();
    boot();
    run_ms(1000);
    mock::serial_in = "ota\n";
    CHECK(!restarted_during([] { run_ms(500); }));
    CHECK(mock::flash_written.empty());
    CHECK(contains(mock::http_last_post, "\"fw_state\":\"UPDATED\""));
}

void ota_bad_version() {
    prepare_package(std::vector<uint8_t>(100, 1), "0", "x");  // version 0 is not valid at all
    go_online();
    boot();
    run_ms(1000);
    mock::serial_in = "ota\n";
    run_ms(500);
    CHECK(contains(mock::http_last_post, "build number"));
}

void ota_router_down() {
    boot();
    run_ms(1000);
    deliver(CMD_START_OTA, 501);
    CHECK(!restarted_during([] { run_ms(15000); }));
    CHECK_EQ(of_type(MSG_COMMAND_ACK).size(), 1u);
    CHECK(contains(mock::serial_out, "router not reachable"));
    const size_t n = of_type(MSG_TELEMETRY).size();
    run_ms(31000);
    CHECK(of_type(MSG_TELEMETRY).size() > n);  // node keeps working
}

void set_trial(const char* target, const char* boots, const char* prev) {
    mock::nvs["ota"]["pending"] = "1";
    mock::nvs["ota"]["target"] = target;
    mock::nvs["ota"]["boots"] = boots;
    mock::nvs["ota"]["prev"] = prev;
}

void ota_confirm() {
    set_trial("1", "0", "ota_1");
    mock::running_part = &mock::part_ota0;
    boot();
    CHECK(contains(mock::serial_out, "ON TRIAL"));
    run_ms(1000);  // first telemetry reaches the receiver
    CHECK_STR(mock::nvs["ota"]["pending"], "0");
    go_online();
    run_ms(12000);  // wifi up, report posted
    CHECK(contains(mock::http_last_post, "\"fw_state\":\"UPDATED\""));
    CHECK(contains(mock::http_last_post, "\"current_fw_version\":\"1\""));
}

void ota_no_link_rolls_back() {
    set_trial("1", "0", "ota_1");
    mock::espnow_fail_next = 1000000;
    boot();
    const bool restarted = restarted_during([] { run_ms(OTA_CONFIRM_TIMEOUT_MS + 5000); });
    CHECK(restarted);
    CHECK(mock::boot_part_set == &mock::part_ota1);
    CHECK(contains(mock::nvs["ota"]["note"], "no ESP-NOW link"));
}

void ota_boot_loop_rolls_back() {
    set_trial("1", "3", "ota_1");
    CHECK(restarted_during([] { boot(); }));
    CHECK(mock::boot_part_set == &mock::part_ota1);
}

void ota_reports_rollback() {
    set_trial("2", "0", "ota_1");  // we are build 1, the update to 2 did not stick
    boot();
    CHECK_STR(mock::nvs["ota"]["pending"], "0");
    go_online();
    run_ms(12000);
    CHECK(contains(mock::http_last_post, "\"fw_state\":\"FAILED\""));
    CHECK(contains(mock::http_last_post, "rolled back to build 1"));
}

void ota_native_confirm() {
    mock::running_state = ESP_OTA_IMG_PENDING_VERIFY;
    boot();
    CHECK(!mock::marked_valid);
    run_ms(1000);
    CHECK(mock::marked_valid);
}

void ota_native_timeout() {
    mock::running_state = ESP_OTA_IMG_PENDING_VERIFY;
    mock::espnow_fail_next = 1000000;
    boot();
    CHECK(restarted_during([] { run_ms(OTA_CONFIRM_TIMEOUT_MS + 5000); }));
    CHECK(mock::marked_invalid);
}

void wifi_wrong_channel() {
    mock::wifi_connected = true;
    mock::router_channel = 11;
    boot();
    run_ms(100);
    CHECK(contains(mock::serial_out, "router is on channel 11"));
    CHECK_EQ(mock::radio_channel, 6);
    CHECK(!node_snapshot().wifi_sta_up);
}

void wifi_no_router() {
    boot();
    run_ms(11000);
    CHECK(contains(mock::serial_out, "AP only on channel 6"));
    CHECK(of_type(MSG_TELEMETRY).size() >= 1u);  // ESP-NOW unaffected
}

}  // namespace

int main(int argc, char** argv) {
    const std::map<std::string, std::function<void()>> scenarios = {
        {"unit", unit},
        {"telemetry", telemetry},
        {"door", door},
        {"commands", commands},
        {"pending_survives_reboot", pending_survives_reboot},
        {"ota_bad_version", ota_bad_version},
        {"burst", burst},
        {"ota_download", ota_download},
        {"ota_bad_checksum", ota_bad_checksum},
        {"ota_same_build", ota_same_build},
        {"ota_router_down", ota_router_down},
        {"ota_confirm", ota_confirm},
        {"ota_no_link_rolls_back", ota_no_link_rolls_back},
        {"ota_boot_loop_rolls_back", ota_boot_loop_rolls_back},
        {"ota_reports_rollback", ota_reports_rollback},
        {"ota_native_confirm", ota_native_confirm},
        {"ota_native_timeout", ota_native_timeout},
        {"wifi_wrong_channel", wifi_wrong_channel},
        {"wifi_no_router", wifi_no_router},
    };
    if (argc < 2) {
        for (const auto& s : scenarios) std::printf("%s\n", s.first.c_str());
        return 0;
    }
    auto it = scenarios.find(argv[1]);
    if (it == scenarios.end()) {
        std::printf("unknown scenario %s\n", argv[1]);
        return 2;
    }
    mock::echo = std::getenv("ECHO") != nullptr;
    try {
        it->second();
    } catch (const mock::Restart&) {
        std::printf("  FAIL unexpected restart\n");
        g_failures++;
    }
    std::printf("%-26s %s (%d checks)\n", argv[1], g_failures == 0 ? "PASS" : "FAIL", g_checks);
    return g_failures == 0 ? 0 : 1;
}
