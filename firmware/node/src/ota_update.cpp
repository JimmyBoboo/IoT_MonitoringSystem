#include "ota_update.h"

#include <Arduino.h>
#include <MD5Builder.h>
#include <Preferences.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>
#include <mbedtls/version.h>

#include "config.h"
#include "coreiot_http.h"
#include "mini_json.h"
#include "secrets.h"
#include "version.h"
#include "wifi_link.h"

// With app rollback compiled into the bootloader, Arduino-ESP32 would mark a new image
// valid before setup(). Returning true here keeps it PENDING_VERIFY until we confirm it.
extern "C" bool verifyRollbackLater() {
    return true;
}

namespace {

bool trial = false;          // running image is on trial (not confirmed yet)
bool confirmed = false;
bool native_verify = false;  // bootloader started us as PENDING_VERIFY
uint32_t confirm_deadline_ms = 0;
bool requested = false;

// fw_state report waiting for the router (posted from ota_update_tick).
String report_state;
String report_error;
bool report_identity = true;  // post current_fw_title/version once after boot
uint32_t next_report_ms = 0;
uint8_t report_tries = 0;

String identity_fields() {
    String s = "\"current_fw_title\":\"" FW_TITLE "\",\"current_fw_version\":\"";
    s += String(FW_BUILD);
    s += "\",\"fw_build\":";
    s += String(FW_BUILD);
    return s;
}

String report_json(const String& state, const String& error) {
    String json = "{";
    json += identity_fields();
    if (state.length() > 0) {
        json += ",\"fw_state\":\"" + state + "\"";
    }
    if (error.length() > 0) {
        String clean = error;
        clean.replace("\"", "'");
        json += ",\"fw_error\":\"" + clean + "\"";
    }
    json += "}";
    return json;
}

// Best effort, used while the download runs (the router is up then).
void post_state(const char* state, const char* error = "") {
    Serial.printf("[ota] fw_state %s %s\n", state, error);
    if (!coreiot_post_telemetry(report_json(state, error))) {
        report_state = state;  // keep the last one for a later retry
        report_error = error;
        report_tries = 0;
    }
}

void queue_report(const char* state, const String& error) {
    report_state = state;
    report_error = error;
    report_tries = 0;
    next_report_ms = 0;
}

void rollback(const char* reason) {
    Serial.printf("[ota] rolling back: %s\n", reason);
    Preferences prefs;
    if (prefs.begin("ota", false)) {
        prefs.putString("note", reason);  // the old image reports it as fw_error
        prefs.end();
    }
    if (native_verify) {
        esp_ota_mark_app_invalid_rollback_and_reboot();  // does not return on success
    }
    Preferences p2;
    String prev_label;
    if (p2.begin("ota", true)) {
        prev_label = p2.getString("prev", "");
        p2.end();
    }
    const esp_partition_t* prev = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, prev_label.c_str());
    if (prev != nullptr && esp_ota_set_boot_partition(prev) == ESP_OK) {
        delay(100);
        ESP.restart();
    }
    Serial.println("[ota] no previous image to roll back to; keeping this one");
    trial = false;
}

void fail(const char* reason) {
    post_state("FAILED", reason);
}

String url_encode(const char* s) {
    String out;
    const char* hex = "0123456789ABCDEF";
    for (; *s != '\0'; s++) {
        const char c = *s;
        if (isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += c;
        } else {
            out += '%';
            out += hex[(c >> 4) & 0x0F];
            out += hex[c & 0x0F];
        }
    }
    return out;
}

// ---- checksum ---------------------------------------------------------------------

struct Digest {
    bool sha256 = false;
    mbedtls_sha256_context sha;
    MD5Builder md5;
};

void digest_begin(Digest* d) {
    if (d->sha256) {
        mbedtls_sha256_init(&d->sha);
#if MBEDTLS_VERSION_NUMBER >= 0x03000000
        mbedtls_sha256_starts(&d->sha, 0);
#else
        mbedtls_sha256_starts_ret(&d->sha, 0);
#endif
    } else {
        d->md5.begin();
    }
}

void digest_add(Digest* d, const uint8_t* data, size_t len) {
    if (d->sha256) {
#if MBEDTLS_VERSION_NUMBER >= 0x03000000
        mbedtls_sha256_update(&d->sha, data, len);
#else
        mbedtls_sha256_update_ret(&d->sha, data, len);
#endif
    } else {
        d->md5.add(const_cast<uint8_t*>(data), static_cast<uint16_t>(len));
    }
}

String digest_hex(Digest* d) {
    if (d->sha256) {
        uint8_t out[32];
#if MBEDTLS_VERSION_NUMBER >= 0x03000000
        mbedtls_sha256_finish(&d->sha, out);
#else
        mbedtls_sha256_finish_ret(&d->sha, out);
#endif
        mbedtls_sha256_free(&d->sha);
        String hex;
        char two[3];
        for (uint8_t b : out) {
            snprintf(two, sizeof(two), "%02x", b);
            hex += two;
        }
        return hex;
    }
    d->md5.calculate();
    return d->md5.toString();
}

struct DownloadCtx {
    Digest digest;
    size_t written = 0;
};

bool sink(const uint8_t* data, size_t len, void* user) {
    DownloadCtx* ctx = static_cast<DownloadCtx*>(user);
    digest_add(&ctx->digest, data, len);
    if (Update.write(const_cast<uint8_t*>(data), len) != len) {
        Serial.printf("[ota] flash write failed: %s\n", Update.errorString());
        return false;
    }
    ctx->written += len;
    return true;
}

bool wait_for_router(uint32_t timeout_ms) {
    wifi_link_retry_now();
    const uint32_t start = millis();
    while (!wifi_link_sta_up() && millis() - start < timeout_ms) {
        wifi_link_tick();
        delay(50);
    }
    return wifi_link_sta_up();
}

}  // namespace

const char* ota_update_rollback_mode() {
#if defined(CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE) || defined(CONFIG_APP_ROLLBACK_ENABLE)
    return "bootloader";
#else
    return "software";
#endif
}

void ota_update_init() {
    const esp_partition_t* running = esp_ota_get_running_partition();
    esp_ota_img_states_t img_state;
    native_verify = running != nullptr &&
                    esp_ota_get_state_partition(running, &img_state) == ESP_OK &&
                    img_state == ESP_OTA_IMG_PENDING_VERIFY;

    Preferences prefs;
    if (!prefs.begin("ota", false)) {
        return;
    }
    const String note = prefs.getString("note", "");
    if (note.length() > 0) {
        queue_report("FAILED", note);  // a previous update was rolled back
        prefs.remove("note");
    }
    if (prefs.getUChar("pending", 0) != 0) {
        const uint16_t target = prefs.getUShort("target", 0);
        if (target != FW_BUILD) {
            // We are not the image that was installed: the bootloader or our fallback
            // went back to this one.
            if (note.length() == 0) {
                queue_report("FAILED", String("rolled back to build ") + FW_BUILD);
            }
            prefs.putUChar("pending", 0);
        } else {
            const uint8_t boots = prefs.getUChar("boots", 0) + 1;
            prefs.putUChar("boots", boots);
            trial = true;
            if (!native_verify && boots > OTA_MAX_UNCONFIRMED_BOOTS) {
                prefs.end();
                rollback("rebooted 3 times without an ESP-NOW link");
                return;
            }
        }
    }
    prefs.end();
    if (native_verify) {
        trial = true;
    }
    if (trial) {
        confirm_deadline_ms = millis() + OTA_CONFIRM_TIMEOUT_MS;
    }
    Serial.printf("[ota] build %d (%s), partition %s, rollback: %s%s\n", FW_BUILD, FW_TITLE,
                  running != nullptr ? running->label : "?", ota_update_rollback_mode(),
                  trial ? ", ON TRIAL until first ESP-NOW success" : "");
}

void ota_update_note_link_ok() {
    if (!trial || confirmed) {
        return;
    }
    confirmed = true;
    trial = false;
    if (native_verify) {
        esp_ota_mark_app_valid_cancel_rollback();
    }
    Preferences prefs;
    if (prefs.begin("ota", false)) {
        prefs.putUChar("pending", 0);
        prefs.putUChar("boots", 0);
        prefs.end();
    }
    queue_report("UPDATED", "");
    Serial.printf("[ota] build %d confirmed by the first ESP-NOW delivery\n", FW_BUILD);
}

void ota_update_tick() {
    const uint32_t now = millis();
    if (trial && !confirmed && static_cast<int32_t>(now - confirm_deadline_ms) >= 0) {
        rollback("no ESP-NOW link within 120 s after the update");
    }
    const bool have_report = report_identity || report_state.length() > 0;
    if (have_report && wifi_link_sta_up() && static_cast<int32_t>(now - next_report_ms) >= 0) {
        if (coreiot_post_telemetry(report_json(report_state, report_error))) {
            report_identity = false;
            report_state = "";
            report_error = "";
        } else if (++report_tries >= 30) {
            report_identity = false;  // give up after ~5 min
            report_state = "";
            report_error = "";
        }
        next_report_ms = now + 10000;
    }
}

void ota_update_request() {
    requested = true;
}

bool ota_update_pending_request() {
    return requested;
}

void ota_update_start() {
    requested = false;
    Serial.println("[ota] start");
    if (!wait_for_router(12000)) {
        Serial.println("[ota] router not reachable, cannot download");
        queue_report("FAILED", "router not reachable");
        return;
    }

    String body;
    if (!coreiot_get_shared_attributes("fw_title,fw_version,fw_size,fw_checksum,fw_checksum_algorithm",
                                       &body)) {
        fail("cannot read firmware info");
        return;
    }
    char title[48] = "";
    char version[24] = "";
    char checksum[130] = "";
    char algo[16] = "";
    double size = 0;
    if (!mini_json::get_string(body.c_str(), "fw_title", title, sizeof(title)) ||
        !mini_json::get_string(body.c_str(), "fw_version", version, sizeof(version)) ||
        !mini_json::get_number(body.c_str(), "fw_size", &size)) {
        fail("no OTA package assigned to this device");
        return;
    }
    mini_json::get_string(body.c_str(), "fw_checksum", checksum, sizeof(checksum));
    mini_json::get_string(body.c_str(), "fw_checksum_algorithm", algo, sizeof(algo));

    if (strcmp(title, FW_TITLE) != 0) {
        fail("package title is not " FW_TITLE);
        return;
    }
    const long target = atol(version);
    if (target <= 0 || target > 65535) {
        fail("package version must be a build number, e.g. 2");
        return;
    }
    if (target == FW_BUILD) {
        post_state("UPDATED");
        Serial.println("[ota] already on this build");
        return;
    }
    if (target < FW_BUILD) {
        fail("package is older than the running build (no downgrade)");
        return;
    }

    DownloadCtx ctx;
    if (strcasecmp(algo, "SHA256") == 0) {
        ctx.digest.sha256 = true;
    } else if (strcasecmp(algo, "MD5") == 0) {
        ctx.digest.sha256 = false;
    } else {
        fail("checksum algorithm must be SHA256 or MD5");
        return;
    }
    const size_t fw_size = static_cast<size_t>(size);
    if (fw_size == 0 || !Update.begin(fw_size)) {
        fail("firmware does not fit the OTA partition");
        return;
    }

    post_state("DOWNLOADING");
    const uint32_t t0 = millis();
    digest_begin(&ctx.digest);
    String url = coreiot_url("/firmware?title=");
    url += url_encode(title);
    url += "&version=";
    url += url_encode(version);
    if (!coreiot_download(url, fw_size, sink, &ctx)) {
        Update.abort();
        fail("download failed");
        return;
    }
    post_state("DOWNLOADED");

    const String got = digest_hex(&ctx.digest);
    if (strlen(checksum) > 0 && !got.equalsIgnoreCase(checksum)) {
        Update.abort();
        fail("checksum mismatch");
        return;
    }
    post_state("VERIFIED");

    const esp_partition_t* running = esp_ota_get_running_partition();
    post_state("UPDATING");
    if (!Update.end(false)) {
        fail(Update.errorString());
        return;
    }
    Preferences prefs;
    if (prefs.begin("ota", false)) {
        prefs.putUChar("pending", 1);
        prefs.putUChar("boots", 0);
        prefs.putUShort("target", static_cast<uint16_t>(target));
        prefs.putString("prev", running != nullptr ? running->label : "");
        prefs.remove("note");
        prefs.end();
    }
    Serial.printf("[ota] %u bytes in %lu ms, rebooting into build %ld\n",
                  static_cast<unsigned>(ctx.written), static_cast<unsigned long>(millis() - t0),
                  target);
    delay(300);
    ESP.restart();
}
