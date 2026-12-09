// Host tests for the receiver firmware (Member A): line format, command parsing, and
// the radio <-> serial bridge in main.cpp driven through the mocks.
#include "receiver_format.h"
#include "test_common.h"

int g_failures = 0;
int g_checks = 0;

void setup();
void loop();

namespace {

const uint8_t NODE1[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x01};
const uint8_t NODE2[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x02};
const uint8_t STRANGER[6] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06};

std::string format(const node_msg_t& m, int rssi) {
    char buf[256];
    const size_t n = format_uplink(m, rssi, buf, sizeof(buf));
    return n > 0 ? std::string(buf) : std::string("<none>");
}

void formatting() {
    char b[16];
    format_x10(-182, b, sizeof(b));
    CHECK_STR(b, "-18.2");
    format_x10(50, b, sizeof(b));
    CHECK_STR(b, "5.0");
    format_x10(-5, b, sizeof(b));
    CHECK_STR(b, "-0.5");
    format_x10(0, b, sizeof(b));
    CHECK_STR(b, "0.0");

    node_msg_t m{1, MSG_TELEMETRY, 42, 615, 0, STATUS_SENSOR_OK, 1042, 100, 50, 3};
    // Exactly the frozen example line from docs/message-format.md.
    CHECK_STR(format(m, -58),
              "{\"node_id\":1,\"type\":\"telemetry\",\"temperature\":4.2,\"humidity\":61.5,"
              "\"door_open\":false,\"sensor_ok\":true,\"seq\":1042,\"rssi\":-58,\"temp_max\":5.0,"
              "\"fw_build\":3}");
    m.msg_type = MSG_DOOR_EVENT;
    m.door_open = 1;
    CHECK(contains(format(m, -58), "\"type\":\"door_event\""));
    CHECK(contains(format(m, -58), "\"door_open\":true"));
    m.msg_type = MSG_TELEMETRY;
    m.status = 0;
    m.temp_c_x10 = TEMP_INVALID_X10;
    m.hum_x10 = HUM_INVALID_X10;
    CHECK(contains(format(m, -58), "\"temperature\":null,\"humidity\":null"));
    CHECK(contains(format(m, -58), "\"sensor_ok\":false"));

    node_msg_t ack{2, MSG_COMMAND_ACK, 0, 0, 0, 1, 77, 5, -150, 3};
    CHECK_STR(format(ack, -61),
              "{\"node_id\":2,\"type\":\"ack\",\"cmd_seq\":77,\"ok\":true,\"temp_max\":-15.0,\"fw_build\":3,\"rssi\":-61}");
    ack.status |= STATUS_COMMAND_REJECTED;
    CHECK(contains(format(ack, -61), "\"ok\":false"));
    node_msg_t rep{1, MSG_CONFIG_REPORT, 0, 0, 0, STATUS_SENSOR_OK | STATUS_LOCAL_CONFIG, 1050, 5, 40, 3};
    CHECK_STR(format(rep, -58),
              "{\"node_id\":1,\"type\":\"config_report\",\"temp_max\":4.0,\"local_request\":true,\"seq\":1050,\"fw_build\":3,\"rssi\":-58}");
    node_msg_t bad = rep;
    bad.msg_type = 9;
    CHECK_STR(format(bad, 0), "<none>");
}

void parsing() {
    node_cmd_t c;
    CHECK(parse_command_line("{\"node_id\":1,\"cmd\":\"set_config\",\"temp_max\":5.0,"
                             "\"temp_delay_s\":300,\"door_max_s\":120,\"cmd_seq\":77}", &c) == CmdParse::Ok);
    CHECK_EQ(c.node_id, 1);
    CHECK_EQ(c.cmd, CMD_SET_CONFIG);
    CHECK_EQ(c.temp_max_x10, 50);
    CHECK_EQ(c.temp_delay_s, 300);
    CHECK_EQ(c.door_max_s, 120);
    CHECK_EQ(c.cmd_seq, 77u);

    CHECK(parse_command_line("{\"node_id\":2,\"cmd\":\"set_config\",\"temp_max\":-18.25,\"cmd_seq\":5}", &c) == CmdParse::Ok);
    CHECK_EQ(c.temp_max_x10, -183);
    CHECK_EQ(c.temp_delay_s, DELAY_UNCHANGED);
    CHECK_EQ(c.door_max_s, DELAY_UNCHANGED);
    CHECK(parse_command_line("{\"node_id\":2,\"cmd\":\"set_config\",\"temp_max\":null,\"door_max_s\":60,\"cmd_seq\":6}", &c) == CmdParse::Ok);
    CHECK_EQ(c.temp_max_x10, TEMP_MAX_UNCHANGED);
    CHECK_EQ(c.door_max_s, 60);

    CHECK(parse_command_line("{\"node_id\":1,\"cmd\":\"silence_alarm\",\"cmd_seq\":8}", &c) == CmdParse::Ok);
    CHECK_EQ(c.cmd, CMD_SILENCE_ALARM);
    CHECK(parse_command_line("{\"node_id\":1,\"cmd\":\"start_ota\",\"cmd_seq\":9}", &c) == CmdParse::Ok);
    CHECK_EQ(c.cmd, CMD_START_OTA);
    CHECK(parse_command_line("{\"node_id\":1,\"cmd\":\"ping\",\"cmd_seq\":10}", &c) == CmdParse::Ok);

    CHECK(parse_command_line("hello", &c) == CmdParse::NotJson);
    CHECK(parse_command_line("{\"node_id\":1,\"cmd\":\"ping\"}", &c) == CmdParse::MissingField);
    CHECK(parse_command_line("{\"node_id\":3,\"cmd\":\"ping\",\"cmd_seq\":1}", &c) == CmdParse::BadNode);
    CHECK(parse_command_line("{\"node_id\":1,\"cmd\":\"reboot\",\"cmd_seq\":1}", &c) == CmdParse::UnknownCmd);
    CHECK(parse_command_line("{\"node_id\":1,\"cmd\":\"set_config\",\"temp_max\":20,\"cmd_seq\":1}", &c) == CmdParse::OutOfRange);
    CHECK(parse_command_line("{\"node_id\":1,\"cmd\":\"set_config\",\"temp_delay_s\":2,\"cmd_seq\":1}", &c) == CmdParse::OutOfRange);
}

void bridge() {
    setup();
    CHECK(contains(mock::serial_out, "\"event\":\"boot\""));
    CHECK(contains(mock::serial_out, "\"channel\":6"));
    CHECK_EQ(mock::peers.size(), 2u);
    CHECK_EQ(mock::radio_channel, 6);
    mock::serial_out.clear();

    node_msg_t m{1, MSG_TELEMETRY, 42, 615, 0, STATUS_SENSOR_OK, 1042, 100, 50, 3};
    mock::espnow_deliver(NODE1, &m, sizeof(m), -58);
    loop();
    CHECK(contains(mock::serial_out, "{\"node_id\":1,\"type\":\"telemetry\",\"temperature\":4.2"));
    CHECK(contains(mock::serial_out, "\"rssi\":-58"));
    mock::serial_out.clear();

    mock::espnow_deliver(STRANGER, &m, sizeof(m), -40);  // not allow-listed
    m.node_id = 1;
    mock::espnow_deliver(NODE2, &m, sizeof(m), -40);  // node 2's MAC claims node_id 1
    mock::espnow_deliver(NODE1, &m, 5, -40);          // wrong length
    const uint8_t elsewhere[6] = {7, 7, 7, 7, 7, 7};
    m.node_id = 1;
    mock::espnow_deliver(STRANGER, &m, sizeof(m), -40, elsewhere);  // unicast to another board
    loop();
    CHECK(!contains(mock::serial_out, "\"type\":\"telemetry\""));
    CHECK(contains(mock::serial_out, "unknown_sender"));
    CHECK(contains(mock::serial_out, "node_id 1 from the MAC of node 2"));
    mock::serial_out.clear();

    mock::serial_in = "{\"node_id\":2,\"cmd\":\"set_config\",\"temp_max\":-16.0,\"cmd_seq\":91}\n";
    loop();
    auto cmds = sent_as<node_cmd_t>();
    CHECK_EQ(cmds.size(), 1u);
    CHECK(cmds.size() == 1 && cmds[0].node_id == 2 && cmds[0].temp_max_x10 == -160 && cmds[0].cmd_seq == 91u);
    CHECK(std::memcmp(mock::espnow_sent.back().mac, NODE2, 6) == 0);
    CHECK(contains(mock::serial_out, "\"cmd_seq\":91,\"delivered\":true,\"attempts\":1"));
    mock::serial_out.clear();

    mock::espnow_fail_next = 4;
    mock::serial_in = "{\"node_id\":1,\"cmd\":\"ping\",\"cmd_seq\":92}\n";
    loop();
    CHECK(contains(mock::serial_out, "\"delivered\":false,\"attempts\":4"));
    mock::serial_out.clear();

    mock::serial_in = "{\"node_id\":1,\"cmd\":\"explode\",\"cmd_seq\":93}\nnot json\n";
    loop();
    CHECK(contains(mock::serial_out, "unknown_cmd"));
    CHECK(contains(mock::serial_out, "not_json"));

    mock::serial_out.clear();
    mock::now_ms = 61000;
    loop();
    CHECK(contains(mock::serial_out, "\"event\":\"stats\",\"rx\":2"));
    CHECK(contains(mock::serial_out, "\"not_for_us\":1"));
}

}  // namespace

int main() {
    formatting();
    parsing();
    bridge();
    std::printf("%-26s %s (%d checks)\n", "receiver", g_failures == 0 ? "PASS" : "FAIL", g_checks);
    return g_failures == 0 ? 0 : 1;
}
