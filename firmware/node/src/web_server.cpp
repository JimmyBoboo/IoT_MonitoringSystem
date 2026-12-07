// T07, FR3. Member B. Local web page on the node, built on Member A's WiFi module.
//
// Place in the course framework (Chou, Precision: Things, Connect, Collect, Learn, Do):
//  - Things: software on the Thing itself. Small memory footprint (one static page in
//    flash, JSON built in a stack buffer) and it never blocks the real-time loop that
//    reads the sensor and runs ESP-NOW.
//  - Connect: the application layer (HTTP) over WiFi, on the node's own AP or the router.
//  - Do: a local application for the staff at the cold unit. It still works when the
//    gateway or the internet is down, which is the "improved safety" outcome.
//  - Security: one-factor authentication (PIN) before the only write, temp_max, plus a
//    lock-out against brute force. Reading values needs no PIN.
//
// Same pattern as the Lab 4 web server: Arduino WebServer on port 80, routes registered
// with server.on(), and server.handleClient() called from loop() (web_server_tick).
// Reachable on both interfaces of the AP+STA radio:
//   http://<router IP>/      when the node has joined the router (STA)
//   http://192.168.4.1/      on the node's own AP "ColdNode-<id>" (always on)
//
// Routes
//   GET  /             HTML page; its script polls /api/status every 2 s
//   GET  /api/status   current values as JSON (node_snapshot())
//   POST /api/temp_max form fields pin, temp_max -> node_request_temp_max()
//   POST /api/silence  silence the local alarm  -> node_request_silence()
//
// The page never touches the radio or flash itself. node_api.h only queues the request;
// the main loop applies temp_max, stores it in flash and sends the config report
// (msg_type 3), which the gateway forwards to CoreIOT as temp_max_req (TC7).

#include "web_server.h"

#include <Arduino.h>
#include <WebServer.h>
#include <WiFi.h>
#include <math.h>
#include <string.h>

#include "node_api.h"
#include "secrets.h"
#include "wifi_link.h"

#ifndef WEB_PIN
#error "WEB_PIN is missing in secrets.h (see secrets.h.example)"
#endif

namespace {

constexpr uint16_t HTTP_PORT = 80;
// Brute-force guard for the 4-digit PIN: after MAX_PIN_FAILS wrong tries, refuse every
// PIN for PIN_LOCK_MS.
constexpr uint8_t MAX_PIN_FAILS = 5;
constexpr uint32_t PIN_LOCK_MS = 60000;

WebServer server(HTTP_PORT);
bool started = false;
uint8_t pin_fails = 0;
uint32_t pin_locked_since_ms = 0;
bool pin_locked = false;

const char PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Cold unit</title>
<style>
  body { font-family: sans-serif; margin: 1rem; color: #1a1a1a; background: #fff; max-width: 32rem; }
  h1 { font-size: 1.3rem; margin-bottom: .2rem; }
  .sub { color: #555; margin-top: 0; }
  table { border-collapse: collapse; width: 100%; margin: 1rem 0; }
  td { border-bottom: 1px solid #ddd; padding: .45rem .3rem; }
  td:first-child { color: #444; width: 45%; }
  .big { font-size: 1.6rem; font-weight: 600; }
  .alarm { color: #b00020; font-weight: 600; }
  .ok { color: #1b5e20; }
  fieldset { border: 1px solid #ccc; margin: 1rem 0; padding: .8rem; }
  input { font-size: 1rem; padding: .3rem; width: 6rem; }
  button { font-size: 1rem; padding: .35rem .8rem; }
  #msg { min-height: 1.2rem; }
</style>
</head>
<body>
<h1 id="title">Cold unit</h1>
<p class="sub" id="sub">Loading…</p>
<table>
  <tr><td>Temperature</td><td class="big" id="temp">—</td></tr>
  <tr><td>Humidity</td><td id="hum">—</td></tr>
  <tr><td>Door</td><td id="door">—</td></tr>
  <tr><td>Sensor</td><td id="sensor">—</td></tr>
  <tr><td>Local alarm</td><td id="alarm">—</td></tr>
  <tr><td>temp_max</td><td id="tmax">—</td></tr>
  <tr><td>Delays</td><td id="delays">—</td></tr>
  <tr><td>Router (STA)</td><td id="wifi">—</td></tr>
  <tr><td>Firmware / uptime</td><td id="fw">—</td></tr>
  <tr><td>ESP-NOW sent / failed</td><td id="espnow">—</td></tr>
</table>

<fieldset>
  <legend>Change temp_max (PIN required)</legend>
  <form id="tform">
    <label>New value (°C) <input id="tval" type="number" step="0.1" min="-30" max="15" required></label><br><br>
    <label>PIN <input id="pin" type="password" inputmode="numeric" autocomplete="off" required></label>
    <button type="submit">Save</button>
  </form>
  <p>The node stores the value at once and sends it to CoreIOT, which confirms it.</p>
</fieldset>

<button id="silence">Silence local alarm</button>
<p id="msg"></p>

<script>
const $ = id => document.getElementById(id);
const fmt = (v, unit) => v === null ? '—' : v.toFixed(1) + ' ' + unit;
function show(s) {
  $('title').textContent = 'Cold unit ' + s.device;
  $('sub').textContent = 'Updated ' + new Date().toLocaleTimeString() + ' · node ' + s.node_id;
  $('temp').textContent = fmt(s.temperature, '°C');
  $('temp').className = 'big' + (s.temperature !== null && s.temperature > s.temp_max ? ' alarm' : '');
  $('hum').textContent = fmt(s.humidity, '%');
  $('door').textContent = s.door_open ? 'open' : 'closed';
  $('sensor').innerHTML = s.sensor_ok ? '<span class="ok">ok</span>' : '<span class="alarm">fault</span>';
  $('alarm').innerHTML = s.local_alarm
    ? '<span class="alarm">ON</span>' + (s.alarm_silenced ? ' (silenced)' : '')
    : (s.alarm_silenced ? 'off (silenced)' : 'off');
  $('tmax').textContent = s.temp_max.toFixed(1) + ' °C' + (s.config_pending ? ' (waiting for CoreIOT)' : '');
  $('delays').textContent = 'temperature ' + s.temp_delay_s + ' s, door ' + s.door_max_s + ' s';
  $('wifi').textContent = s.wifi_state + (s.sta_ip ? ' · ' + s.sta_ip : '') + ' · ch ' + s.channel;
  $('fw').textContent = 'build ' + s.fw_build + ' · ' + Math.floor(s.uptime_s / 60) + ' min';
  $('espnow').textContent = s.espnow_ok + ' / ' + s.espnow_failed + ' · seq ' + s.last_seq;
}
async function poll() {
  try {
    const r = await fetch('/api/status', {cache: 'no-store'});
    show(await r.json());
  } catch (e) {
    $('sub').textContent = 'No contact with the node';
  }
}
async function post(url, body) {
  const r = await fetch(url, {method: 'POST', body: new URLSearchParams(body)});
  const j = await r.json();
  $('msg').textContent = j.message;
  $('msg').className = j.ok ? 'ok' : 'alarm';
  poll();
}
$('tform').addEventListener('submit', e => {
  e.preventDefault();
  post('/api/temp_max', {temp_max: $('tval').value, pin: $('pin').value});
  $('pin').value = '';
});
$('silence').addEventListener('click', () => post('/api/silence', {}));
poll();
setInterval(poll, 2000);
</script>
</body>
</html>
)HTML";

void send_json(int code, const String& body) {
    server.sendHeader("Cache-Control", "no-store");
    server.send(code, "application/json", body);
}

void send_result(int code, bool ok, const char* message) {
    char body[160];
    snprintf(body, sizeof(body), "{\"ok\":%s,\"message\":\"%s\"}", ok ? "true" : "false",
             message);
    send_json(code, body);
}

// Compare without stopping at the first wrong digit, so the time taken does not tell
// how many leading digits were right.
bool pin_matches(const String& given) {
    const char* expected = WEB_PIN;
    const size_t n = strlen(expected);
    uint8_t diff = given.length() == n ? 0 : 1;
    for (size_t i = 0; i < n; ++i) {
        const char c = i < given.length() ? given[i] : 0;
        diff |= static_cast<uint8_t>(c ^ expected[i]);
    }
    return diff == 0;
}

bool pin_is_locked() {
    if (pin_locked && millis() - pin_locked_since_ms >= PIN_LOCK_MS) {
        pin_locked = false;
        pin_fails = 0;
    }
    return pin_locked;
}

void handle_root() {
    server.sendHeader("Cache-Control", "no-store");
    server.send_P(200, "text/html; charset=utf-8", PAGE);
}

void handle_status() {
    const NodeSnapshot s = node_snapshot();
    char temp[12] = "null";
    char hum[12] = "null";
    if (s.sensor_ok && !isnan(s.temperature_c)) {
        snprintf(temp, sizeof(temp), "%.1f", s.temperature_c);
    }
    if (s.sensor_ok && !isnan(s.humidity_pct)) {
        snprintf(hum, sizeof(hum), "%.1f", s.humidity_pct);
    }
    const bool sta = wifi_link_sta_up();
    const String sta_ip = sta ? WiFi.localIP().toString() : String("");

    char body[640];
    snprintf(body, sizeof(body),
             "{\"node_id\":%u,\"device\":\"%s\",\"temperature\":%s,\"humidity\":%s,"
             "\"door_open\":%s,\"sensor_ok\":%s,\"temp_max\":%.1f,\"temp_delay_s\":%u,"
             "\"door_max_s\":%u,\"local_alarm\":%s,\"alarm_silenced\":%s,"
             "\"config_pending\":%s,\"wifi_state\":\"%s\",\"sta_ip\":\"%s\",\"channel\":%u,"
             "\"uptime_s\":%lu,\"fw_build\":%u,\"last_seq\":%lu,\"espnow_ok\":%lu,"
             "\"espnow_failed\":%lu}",
             s.node_id, s.node_id == 2 ? "freezer-1" : "fridge-1", temp, hum,
             s.door_open ? "true" : "false", s.sensor_ok ? "true" : "false", s.temp_max_c,
             s.temp_delay_s, s.door_max_s, s.local_alarm ? "true" : "false",
             s.alarm_silenced ? "true" : "false", s.config_pending ? "true" : "false",
             wifi_link_state_name(), sta_ip.c_str(), wifi_link_channel(),
             static_cast<unsigned long>(s.uptime_s), s.fw_build,
             static_cast<unsigned long>(s.last_seq), static_cast<unsigned long>(s.espnow_ok),
             static_cast<unsigned long>(s.espnow_failed));
    send_json(200, body);
}

void handle_temp_max() {
    if (pin_is_locked()) {
        send_result(429, false, "Too many wrong PINs. Try again in a minute.");
        return;
    }
    if (!pin_matches(server.arg("pin"))) {
        if (++pin_fails >= MAX_PIN_FAILS) {
            pin_locked = true;
            pin_locked_since_ms = millis();
        }
        Serial.printf("[web] wrong PIN (%u)\n", pin_fails);
        send_result(403, false, "Wrong PIN.");
        return;
    }
    pin_fails = 0;

    const String raw = server.arg("temp_max");
    char* end = nullptr;
    const float value = strtof(raw.c_str(), &end);
    if (raw.length() == 0 || end == raw.c_str() || *end != '\0' || isnan(value)) {
        send_result(400, false, "temp_max must be a number.");
        return;
    }
    // node_request_temp_max checks -30.0 .. 15.0 and only queues the change.
    if (!node_request_temp_max(value)) {
        send_result(400, false, "temp_max must be between -30.0 and 15.0 °C.");
        return;
    }
    Serial.printf("[web] temp_max %.1f requested\n", value);
    send_result(200, true, "Saved. Sent to CoreIOT for confirmation.");
}

void handle_silence() {
    node_request_silence();
    Serial.println("[web] alarm silenced");
    send_result(200, true, "Local alarm silenced.");
}

void handle_not_found() {
    send_result(404, false, "Not found.");
}

}  // namespace

void web_server_start() {
    if (started) {
        return;
    }
    wifi_link_init();  // no-op if main.cpp already started it; never touch the radio here
    server.on("/", HTTP_GET, handle_root);
    server.on("/api/status", HTTP_GET, handle_status);
    server.on("/api/temp_max", HTTP_POST, handle_temp_max);
    server.on("/api/silence", HTTP_POST, handle_silence);
    server.onNotFound(handle_not_found);
    server.begin();
    started = true;
    Serial.printf("[web] http://%s/ (AP)\n", WiFi.softAPIP().toString().c_str());
}

void web_server_tick() {
    if (started) {
        server.handleClient();
    }
}
