#include "node_app.h"

#include <Arduino.h>
#include <WiFi.h>
#include <string.h>

#include "config.h"
#include "espnow_link.h"
#include "local_alarm.h"
#include "node_api.h"
#include "node_config.h"
#include "ota_update.h"
#include "secrets.h"
#include "sensor.h"
#include "version.h"
#include "wifi_link.h"

namespace {

uint32_t seq = 0;
uint32_t next_telemetry_ms = 0;
bool first_sent = false;
bool was_fast = false;
bool last_sensor_ok = false;

portMUX_TYPE snap_lock = portMUX_INITIALIZER_UNLOCKED;
NodeSnapshot snap;
volatile bool pending_tmax = false;
volatile int16_t pending_tmax_x10 = 0;
volatile bool pending_silence = false;

bool have_last_cmd = false;
uint32_t last_cmd_seq = 0;
bool last_cmd_ok = false;

// Config report resend while a local change waits for CoreIOT (every 5 s for the first
// minute, then every 30 s), so one lost frame or a gateway restart cannot lose it.
uint32_t pending_since_ms = 0;
uint32_t next_report_ms = 0;
constexpr uint32_t REPORT_FAST_MS = 5000;
constexpr uint32_t REPORT_SLOW_MS = 30000;
constexpr uint32_t REPORT_FAST_WINDOW_MS = 60000;

struct Burst {
    bool armed = false;
    uint32_t start_ms = 0;
    uint16_t count = 0;
    uint16_t interval_ms = 0;
    uint16_t sent = 0;
    uint16_t acked = 0;
    uint32_t next_ms = 0;
    uint32_t first_seq = 0;
} burst;

bool boot_down = false;
uint32_t boot_down_ms = 0;
bool boot_long_fired = false;

char line[64];
uint8_t line_len = 0;

bool send_message(uint8_t msg_type, uint32_t message_seq, uint8_t extra_status = 0) {
    node_msg_t m;
    node_app_build_message(msg_type, message_seq, &m);
    m.status |= extra_status;
    const bool ok = espnow_link_send(m);
    if (ok) {
        ota_update_note_link_ok();
    }
    return ok;
}

bool send_new(uint8_t msg_type) {
    seq++;
    const bool ok = send_message(msg_type, seq);
    if (!ok) {
        Serial.printf("[app] %s seq %lu not delivered\n",
                      msg_type == MSG_DOOR_EVENT ? "door event" : "message",
                      static_cast<unsigned long>(seq));
    }
    return ok;
}

void send_ack(uint32_t cmd_seq, bool ok) {
    send_message(MSG_COMMAND_ACK, cmd_seq, ok ? 0 : STATUS_COMMAND_REJECTED);
}

bool run_command(const node_cmd_t& cmd) {
    switch (cmd.cmd) {
        case CMD_SET_CONFIG: {
            bool changed = false;
            if (!node_config_apply(cmd.temp_max_x10, cmd.temp_delay_s, cmd.door_max_s, &changed)) {
                Serial.printf("[app] set_config %lu rejected (out of range)\n",
                              static_cast<unsigned long>(cmd.cmd_seq));
                return false;
            }
            // CoreIOT has spoken: whatever it sent is now the truth, local request settled.
            node_config_set_local_pending(false);
            return true;
        }
        case CMD_SILENCE_ALARM:
            local_alarm_silence();
            return true;
        case CMD_START_OTA:
            ota_update_request();
            return true;
        case CMD_PING:
            return true;
        default:
            Serial.printf("[app] unknown command %u\n", cmd.cmd);
            return false;
    }
}

void handle_command(const node_cmd_t& cmd) {
    if (have_last_cmd && cmd.cmd_seq == last_cmd_seq) {
        // The gateway retried because our ack was lost. Ack again, do not run it twice.
        send_ack(cmd.cmd_seq, last_cmd_ok);
        return;
    }
    const bool ok = run_command(cmd);
    have_last_cmd = true;
    last_cmd_seq = cmd.cmd_seq;
    last_cmd_ok = ok;
    // An ack with STATUS_COMMAND_REJECTED tells the gateway at once that it was refused.
    send_ack(cmd.cmd_seq, ok);
    Serial.printf("[app] command %u (cmd_seq %lu) %s\n", cmd.cmd,
                  static_cast<unsigned long>(cmd.cmd_seq), ok ? "done" : "REJECTED");
}

void apply_local_temp_max(int16_t x10) {
    bool changed = false;
    if (!node_config_apply(x10, DELAY_UNCHANGED, DELAY_UNCHANGED, &changed)) {
        return;
    }
    // Pending until CoreIOT answers with set_config; reported now and repeated by
    // tick_config_report(). RuleChain saves it as shared temp_max and CoreIOT pushes it
    // back, which clears the flag. The node never reports in answer to set_config.
    node_config_set_local_pending(true);
    pending_since_ms = millis();
    next_report_ms = pending_since_ms;
}

void tick_config_report(uint32_t now) {
    if (!node_config_local_pending() || static_cast<int32_t>(now - next_report_ms) < 0) {
        return;
    }
    send_new(MSG_CONFIG_REPORT);
    next_report_ms = now + (now - pending_since_ms < REPORT_FAST_WINDOW_MS ? REPORT_FAST_MS
                                                                          : REPORT_SLOW_MS);
}

void start_burst(uint16_t count, uint16_t interval_ms, uint32_t delay_ms) {
    burst = Burst();
    burst.armed = true;
    burst.count = count;
    burst.interval_ms = interval_ms;
    burst.start_ms = millis() + delay_ms;
    burst.next_ms = burst.start_ms;
    Serial.printf("[tc2] burst of %u packets every %u ms starts in %lu s (no retries)\n", count,
                  interval_ms, static_cast<unsigned long>(delay_ms / 1000));
}

// Returns true while a burst owns the radio.
bool tick_burst(uint32_t now) {
    if (!burst.armed) {
        return false;
    }
    if (static_cast<int32_t>(now - burst.next_ms) < 0) {
        return true;
    }
    if (burst.sent == 0) {
        burst.first_seq = seq + 1;
    }
    node_msg_t m;
    seq++;
    node_app_build_message(MSG_TELEMETRY, seq, &m);
    if (espnow_link_send_with_retries(m, 0)) {
        burst.acked++;
    }
    burst.sent++;
    burst.next_ms += burst.interval_ms;
    if (burst.sent >= burst.count) {
        burst.armed = false;
        Serial.printf("[tc2] done: seq %lu..%lu, sent %u, MAC-acked %u (%.1f %%)\n",
                      static_cast<unsigned long>(burst.first_seq), static_cast<unsigned long>(seq),
                      burst.sent, burst.acked, 100.0 * burst.acked / burst.sent);
        next_telemetry_ms = now;  // resume normal reporting at once
    }
    return true;
}

void tick_boot_button(uint32_t now) {
    const bool down = digitalRead(PIN_BOOT) == LOW;
    if (down && !boot_down) {
        boot_down = true;
        boot_down_ms = now;
        boot_long_fired = false;
    } else if (down && boot_down && !boot_long_fired && now - boot_down_ms >= BOOT_LONG_PRESS_MS) {
        boot_long_fired = true;
        start_burst(BURST_DEFAULT_COUNT, BURST_DEFAULT_INTERVAL_MS, BURST_START_DELAY_MS);
    } else if (!down && boot_down) {
        boot_down = false;
        const uint32_t held = now - boot_down_ms;
        if (!boot_long_fired && held >= 30 && held < 1000) {
            local_alarm_silence();
        }
    }
}

void print_status() {
    const NodeSnapshot s = node_snapshot();
    const EspnowStats e = espnow_link_stats();
    Serial.printf("node %u build %u up %lus | T %.1f C H %.1f %% sensor %s | door %s\n",
                  s.node_id, s.fw_build, static_cast<unsigned long>(s.uptime_s), s.temperature_c,
                  s.humidity_pct, s.sensor_ok ? "ok" : "FAIL", s.door_open ? "open" : "closed");
    Serial.printf("temp_max %.1f C, delay %u s, door_max %u s | alarm %s%s\n", s.temp_max_c,
                  s.temp_delay_s, s.door_max_s, s.local_alarm ? "ON" : "off",
                  s.alarm_silenced ? " (silenced)" : "");
    Serial.printf("wifi %s ch %u ip %s mac %s | espnow ok %lu failed %lu retries %lu cmds %lu\n",
                  wifi_link_state_name(), wifi_link_channel(), WiFi.localIP().toString().c_str(),
                  WiFi.macAddress().c_str(), static_cast<unsigned long>(e.sent_ok),
                  static_cast<unsigned long>(e.sent_failed), static_cast<unsigned long>(e.retries),
                  static_cast<unsigned long>(e.cmds_received));
    Serial.printf("seq %lu | rollback %s\n", static_cast<unsigned long>(seq),
                  ota_update_rollback_mode());
}

void run_console_line(char* cmd) {
    char* arg = strchr(cmd, ' ');
    if (arg != nullptr) {
        *arg++ = '\0';
    }
    if (strcmp(cmd, "help") == 0) {
        Serial.println("status | mac | send | silence | tmax <C> | burst [n] [ms] | ota | reboot");
    } else if (strcmp(cmd, "status") == 0) {
        print_status();
    } else if (strcmp(cmd, "mac") == 0) {
        Serial.printf("STA MAC %s (put this in the receiver's secrets.h)\n",
                      WiFi.macAddress().c_str());
    } else if (strcmp(cmd, "send") == 0) {
        Serial.printf("telemetry %s\n", send_new(MSG_TELEMETRY) ? "delivered" : "NOT delivered");
    } else if (strcmp(cmd, "silence") == 0) {
        local_alarm_silence();
    } else if (strcmp(cmd, "tmax") == 0 && arg != nullptr) {
        if (!node_request_temp_max(static_cast<float>(atof(arg)))) {
            Serial.println("out of range (-30 .. 15)");
        }
    } else if (strcmp(cmd, "burst") == 0) {
        uint16_t n = BURST_DEFAULT_COUNT;
        uint16_t ms = BURST_DEFAULT_INTERVAL_MS;
        if (arg != nullptr) {
            n = static_cast<uint16_t>(atoi(arg));
            char* second = strchr(arg, ' ');
            if (second != nullptr) {
                ms = static_cast<uint16_t>(atoi(second + 1));
            }
        }
        if (n > 0 && ms > 0) {
            start_burst(n, ms, 2000);
        }
    } else if (strcmp(cmd, "ota") == 0) {
        ota_update_request();
    } else if (strcmp(cmd, "reboot") == 0) {
        ESP.restart();
    } else if (cmd[0] != '\0') {
        Serial.println("unknown command, type help");
    }
}

void tick_console() {
    while (Serial.available() > 0) {
        const char c = static_cast<char>(Serial.read());
        if (c == '\r') {
            continue;
        }
        if (c == '\n') {
            line[line_len] = '\0';
            run_console_line(line);
            line_len = 0;
        } else if (static_cast<size_t>(line_len) + 1 < sizeof(line)) {
            line[line_len++] = c;
        }
    }
}

void update_snapshot(const AlarmState& alarm) {
    const NodeConfig& c = node_config();
    const EspnowStats e = espnow_link_stats();
    NodeSnapshot s;
    s.node_id = NODE_ID;
    s.sensor_ok = sensor_ok();
    s.temperature_c = sensor_temperature_c();
    s.humidity_pct = sensor_humidity_pct();
    s.door_open = sensor_door_open();
    s.temp_max_c = c.temp_max_x10 / 10.0f;
    s.temp_delay_s = c.temp_delay_s;
    s.door_max_s = c.door_max_s;
    s.local_alarm = alarm.active;
    s.alarm_silenced = alarm.silenced;
    s.config_pending = node_config_local_pending();
    s.wifi_sta_up = wifi_link_sta_up();
    s.uptime_s = millis() / 1000;
    s.fw_build = FW_BUILD;
    s.last_seq = seq;
    s.espnow_ok = e.sent_ok;
    s.espnow_failed = e.sent_failed;
    portENTER_CRITICAL(&snap_lock);
    snap = s;
    portEXIT_CRITICAL(&snap_lock);
}

}  // namespace

int16_t node_app_to_x10(float value) {
    float scaled = value * 10.0f;
    scaled += (scaled >= 0.0f) ? 0.5f : -0.5f;
    if (scaled > 32767.0f) {
        return 32767;
    }
    if (scaled < -32767.0f) {
        return -32767;
    }
    return static_cast<int16_t>(scaled);
}

void node_app_build_message(uint8_t msg_type, uint32_t message_seq, node_msg_t* out) {
    memset(out, 0, sizeof(*out));
    const bool ok = sensor_ok();
    out->node_id = NODE_ID;
    out->msg_type = msg_type;
    out->temp_c_x10 = ok ? node_app_to_x10(sensor_temperature_c()) : TEMP_INVALID_X10;
    out->hum_x10 = ok ? static_cast<uint16_t>(node_app_to_x10(sensor_humidity_pct())) : HUM_INVALID_X10;
    out->door_open = sensor_door_open() ? 1 : 0;
    uint8_t status = 0;
    if (ok) {
        status |= STATUS_SENSOR_OK;
    }
    if (wifi_link_sta_up()) {
        status |= STATUS_WIFI_UP;
    }
    if (local_alarm_state().active) {
        status |= STATUS_LOCAL_ALARM;
    }
    if (node_config_local_pending()) {
        status |= STATUS_LOCAL_CONFIG;
    }
    out->status = status;
    out->seq = message_seq;
    out->uptime_s = millis() / 1000;
    out->temp_max_x10 = node_config().temp_max_x10;
    out->fw_build = FW_BUILD;
}

NodeSnapshot node_snapshot() {
    portENTER_CRITICAL(&snap_lock);
    const NodeSnapshot copy = snap;
    portEXIT_CRITICAL(&snap_lock);
    return copy;
}

bool node_request_temp_max(float celsius) {
    const int16_t x10 = node_app_to_x10(celsius);
    if (!node_config_valid_temp_max(x10)) {
        return false;
    }
    pending_tmax_x10 = x10;
    pending_tmax = true;
    return true;
}

void node_request_silence() {
    pending_silence = true;
}

void node_app_init() {
    pinMode(PIN_BOOT, INPUT_PULLUP);
    memset(&snap, 0, sizeof(snap));
    next_telemetry_ms = millis();
    pending_since_ms = millis();
    next_report_ms = millis() + 2000;  // a local change from before the reboot is still open
    Serial.printf("[app] node %d ready. STA MAC %s. Type help.\n", NODE_ID,
                  WiFi.macAddress().c_str());
}

void node_app_tick() {
    const uint32_t now = millis();
    tick_console();
    tick_boot_button(now);

    const NodeConfig& c = node_config();
    AlarmInputs in;
    in.now_ms = now;
    in.sensor_ok = sensor_ok();
    in.temperature_c = sensor_temperature_c();
    in.door_open = sensor_door_open();
    in.temp_max_c = c.temp_max_x10 / 10.0f;
    in.temp_delay_s = c.temp_delay_s;
    in.door_max_s = c.door_max_s;
    const AlarmState& alarm = local_alarm_tick(in);
    update_snapshot(alarm);

    if (pending_silence) {
        pending_silence = false;
        local_alarm_silence();
    }

    if (ota_update_pending_request()) {
        ota_update_start();  // reboots on success
        return;
    }

    if (tick_burst(now)) {
        return;  // TC2 owns the radio until the burst ends
    }

    node_cmd_t cmd;
    while (espnow_link_take_command(&cmd)) {
        handle_command(cmd);
    }

    if (pending_tmax) {
        pending_tmax = false;
        apply_local_temp_max(pending_tmax_x10);
    }
    tick_config_report(now);

    if (sensor_take_door_event()) {
        Serial.printf("[app] door %s\n", sensor_door_open() ? "opened" : "closed");
        send_new(MSG_DOOR_EVENT);
        next_telemetry_ms = now + TELEMETRY_FAST_PERIOD_MS;
    }

    const bool fast = alarm.temp_over || alarm.active || sensor_door_open();
    if (fast && !was_fast && static_cast<int32_t>(next_telemetry_ms - now) > 0) {
        next_telemetry_ms = now;  // report the breach at once instead of up to 30 s later
    }
    was_fast = fast;
    if (first_sent && sensor_ok() != last_sensor_ok) {
        next_telemetry_ms = now;  // sensor failed or recovered: tell the gateway at once
    }
    last_sensor_ok = sensor_ok();

    if (!first_sent && !sensor_has_reading() && now < 3000) {
        return;  // give the DHT20 its first reading before the first telemetry
    }
    if (static_cast<int32_t>(now - next_telemetry_ms) >= 0) {
        send_new(MSG_TELEMETRY);
        first_sent = true;
        next_telemetry_ms = now + (fast ? TELEMETRY_FAST_PERIOD_MS : TELEMETRY_PERIOD_MS);
    }
}
