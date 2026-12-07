// T07: local web page on the node (same setup as the Lab 4 web server).

#include "web_server.h"

#include <Arduino.h>
#include <WebServer.h>
#include <WiFi.h>

#include "node_api.h"
#include "secrets.h"
#include "wifi_link.h"

namespace {

WebServer server(80);
bool started = false;

// lock the PIN for a minute after 5 wrong tries
int wrong_pins = 0;
uint32_t locked_at = 0;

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

void send_result(int code, bool ok, const char* msg) {
    char body[128];
    snprintf(body, sizeof(body), "{\"ok\":%s,\"message\":\"%s\"}", ok ? "true" : "false", msg);
    server.send(code, "application/json", body);
}

void handle_root() {
    server.send_P(200, "text/html; charset=utf-8", PAGE);
}

void handle_status() {
    NodeSnapshot s = node_snapshot();

    // null when the DHT20 fails, same as on the serial line
    char temp[12] = "null";
    char hum[12] = "null";
    if (s.sensor_ok) {
        snprintf(temp, sizeof(temp), "%.1f", s.temperature_c);
        snprintf(hum, sizeof(hum), "%.1f", s.humidity_pct);
    }
    String ip = wifi_link_sta_up() ? WiFi.localIP().toString() : "";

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
             wifi_link_state_name(), ip.c_str(), wifi_link_channel(), (unsigned long)s.uptime_s,
             s.fw_build, (unsigned long)s.last_seq, (unsigned long)s.espnow_ok,
             (unsigned long)s.espnow_failed);
    server.send(200, "application/json", body);
}

void handle_temp_max() {
    if (wrong_pins >= 5) {
        if (millis() - locked_at < 60000) {
            send_result(429, false, "Too many wrong PINs. Try again in a minute.");
            return;
        }
        wrong_pins = 0;
    }
    if (server.arg("pin") != WEB_PIN) {
        wrong_pins++;
        locked_at = millis();
        send_result(403, false, "Wrong PIN.");
        return;
    }
    wrong_pins = 0;

    float value = server.arg("temp_max").toFloat();
    // node_api checks the range (-30 to 15) and the main loop sends the config report
    if (server.arg("temp_max").length() == 0 || !node_request_temp_max(value)) {
        send_result(400, false, "temp_max must be between -30.0 and 15.0.");
        return;
    }
    Serial.printf("[web] temp_max %.1f requested\n", value);
    send_result(200, true, "Saved. Waiting for CoreIOT to confirm.");
}

void handle_silence() {
    node_request_silence();
    send_result(200, true, "Local alarm silenced.");
}

}  // namespace

void web_server_start() {
    if (started) {
        return;
    }
    wifi_link_init();  // already running, but A's module says to call it
    server.on("/", HTTP_GET, handle_root);
    server.on("/api/status", HTTP_GET, handle_status);
    server.on("/api/temp_max", HTTP_POST, handle_temp_max);
    server.on("/api/silence", HTTP_POST, handle_silence);
    server.onNotFound([]() { send_result(404, false, "Not found."); });
    server.begin();
    started = true;
    Serial.printf("[web] http://%s/\n", WiFi.softAPIP().toString().c_str());
}

void web_server_tick() {
    if (started) {
        server.handleClient();
    }
}
