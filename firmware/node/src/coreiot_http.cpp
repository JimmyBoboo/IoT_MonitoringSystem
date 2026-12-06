#include "coreiot_http.h"

#include <HTTPClient.h>
#include <time.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include "config.h"
#include "secrets.h"
#include "wifi_link.h"

namespace {

#ifdef COREIOT_ROOT_CA
// Certificate dates can only be checked with a real clock, so sync it once over NTP.
bool clock_is_set() {
    constexpr time_t MIN_VALID = 1700000000;  // Nov 2023
    if (time(nullptr) >= MIN_VALID) {
        return true;
    }
    configTime(0, 0, "pool.ntp.org", "time.google.com");
    const uint32_t start = millis();
    while (time(nullptr) < MIN_VALID && millis() - start < 10000) {
        delay(200);
    }
    return time(nullptr) >= MIN_VALID;
}
#endif

bool use_tls() {
    return strncmp(COREIOT_HTTP_BASE, "https://", 8) == 0;
}

// Runs one request with the right client. fn receives a ready HTTPClient.
template <typename Fn>
bool with_client(const String& url, Fn fn) {
    if (!wifi_link_sta_up()) {
        return false;
    }
    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS);
    bool ok = false;
    if (use_tls()) {
        WiFiClientSecure client;
#ifdef COREIOT_ROOT_CA
        if (!clock_is_set()) {
            Serial.println("[http] no valid clock (NTP), cannot check the certificate");
            return false;
        }
        client.setCACert(COREIOT_ROOT_CA);
#else
        client.setInsecure();  // no CA configured: encrypted but not authenticated
#endif
        if (http.begin(client, url)) {
            ok = fn(http);
            http.end();
        }
    } else {
        WiFiClient client;
        if (http.begin(client, url)) {
            ok = fn(http);
            http.end();
        }
    }
    return ok;
}

}  // namespace

String coreiot_url(const char* path_and_query) {
    String url = COREIOT_HTTP_BASE;
    url += "/api/v1/";
    url += COREIOT_TOKEN;
    url += path_and_query;
    return url;
}

bool coreiot_post_telemetry(const String& json) {
    return with_client(coreiot_url("/telemetry"), [&](HTTPClient& http) {
        http.addHeader("Content-Type", "application/json");
        const int code = http.POST(json);
        if (code != 200) {
            Serial.printf("[http] telemetry POST -> %d\n", code);
        }
        return code == 200;
    });
}

bool coreiot_get_shared_attributes(const char* keys, String* body) {
    String path = "/attributes?sharedKeys=";
    path += keys;
    return with_client(coreiot_url(path.c_str()), [&](HTTPClient& http) {
        const int code = http.GET();
        if (code != 200) {
            Serial.printf("[http] attributes GET -> %d\n", code);
            return false;
        }
        *body = http.getString();
        return true;
    });
}

bool coreiot_download(const String& url, size_t expected_size, CoreiotSink sink, void* user) {
    return with_client(url, [&](HTTPClient& http) {
        const int code = http.GET();
        if (code != 200) {
            Serial.printf("[http] firmware GET -> %d\n", code);
            return false;
        }
        const int announced = http.getSize();  // -1 when the server uses chunked encoding
        if (announced >= 0 && static_cast<size_t>(announced) != expected_size) {
            Serial.printf("[http] firmware size %d, expected %u\n", announced,
                          static_cast<unsigned>(expected_size));
            return false;
        }
        WiFiClient* stream = http.getStreamPtr();
        uint8_t buf[1024];
        size_t received = 0;
        uint32_t last_data_ms = millis();
        while (received < expected_size) {
            const size_t avail = stream->available();
            if (avail == 0) {
                if (!http.connected() || millis() - last_data_ms > 10000) {
                    Serial.printf("[http] download stalled at %u of %u bytes\n",
                                  static_cast<unsigned>(received),
                                  static_cast<unsigned>(expected_size));
                    return false;
                }
                delay(2);
                continue;
            }
            size_t want = expected_size - received;
            if (want > sizeof(buf)) {
                want = sizeof(buf);
            }
            if (want > avail) {
                want = avail;
            }
            const int n = stream->readBytes(buf, want);
            if (n <= 0) {
                continue;
            }
            if (!sink(buf, static_cast<size_t>(n), user)) {
                return false;
            }
            received += static_cast<size_t>(n);
            last_data_ms = millis();
        }
        return true;
    });
}
