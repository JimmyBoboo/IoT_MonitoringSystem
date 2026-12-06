#pragma once

#include <Arduino.h>

// Small client for the CoreIOT (ThingsBoard) HTTP device API, used only for OTA (T14):
//   GET  {base}/api/v1/{token}/attributes?sharedKeys=...   firmware info
//   GET  {base}/api/v1/{token}/firmware?title=..&version=.. the binary
//   POST {base}/api/v1/{token}/telemetry                    fw_state reports
// The token is this node's own device token (secrets.h). Telemetry and commands still go
// through ESP-NOW and the gateway; this path is only used while the router is reachable.

String coreiot_url(const char* path_and_query);  // base + /api/v1/<token> + path
bool coreiot_post_telemetry(const String& json);
bool coreiot_get_shared_attributes(const char* keys, String* body);

// Streams a GET response into sink(chunk, length). Fails if the body is not exactly
// expected_size bytes, if sink returns false, or if no data arrives for 10 s.
typedef bool (*CoreiotSink)(const uint8_t* data, size_t length, void* user);
bool coreiot_download(const String& url, size_t expected_size, CoreiotSink sink, void* user);
