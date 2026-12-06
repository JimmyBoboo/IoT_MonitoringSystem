#pragma once

// Tiny read-only JSON helpers for flat objects and for picking keys out of a
// small nested object (the CoreIOT attribute response). No allocation, no library.
// Used by the receiver (command lines from the gateway) and by the node (OTA info).
// Keys are matched as "key" followed by ':' so a value equal to a key name is not a hit.

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

namespace mini_json {

// Returns the closing quote of a string that starts at start (just after the opening quote).
inline const char* string_end(const char* start) {
    for (const char* p = start; *p != '\0'; p++) {
        if (*p == '\\' && p[1] != '\0') {
            p++;
            continue;
        }
        if (*p == '"') {
            return p;
        }
    }
    return nullptr;
}

// Returns a pointer to the first character of the value for key, or nullptr.
inline const char* find_value(const char* json, const char* key) {
    if (json == nullptr || key == nullptr) {
        return nullptr;
    }
    const size_t key_len = strlen(key);
    const char* p = json;
    while ((p = strchr(p, '"')) != nullptr) {
        const char* start = p + 1;
        const char* end = string_end(start);
        if (end == nullptr) {
            return nullptr;
        }
        const char* after = end + 1;
        while (*after == ' ' || *after == '\t' || *after == '\r' || *after == '\n') {
            after++;
        }
        if (*after == ':' && static_cast<size_t>(end - start) == key_len &&
            strncmp(start, key, key_len) == 0) {
            const char* value = after + 1;
            while (*value == ' ' || *value == '\t' || *value == '\r' || *value == '\n') {
                value++;
            }
            return value;
        }
        // Skip over this string (a key or a string value) and continue.
        p = end + 1;
    }
    return nullptr;
}

inline bool get_number(const char* json, const char* key, double* out) {
    const char* v = find_value(json, key);
    if (v == nullptr) {
        return false;
    }
    if (*v == '"') {
        v++;  // tolerate numbers sent as strings, e.g. "fw_version":"4"
    }
    char* end = nullptr;
    const double d = strtod(v, &end);
    if (end == v) {
        return false;
    }
    *out = d;
    return true;
}

inline bool is_null(const char* json, const char* key) {
    const char* v = find_value(json, key);
    return v != nullptr && strncmp(v, "null", 4) == 0;
}

inline bool get_bool(const char* json, const char* key, bool* out) {
    const char* v = find_value(json, key);
    if (v == nullptr) {
        return false;
    }
    if (strncmp(v, "true", 4) == 0) {
        *out = true;
        return true;
    }
    if (strncmp(v, "false", 5) == 0) {
        *out = false;
        return true;
    }
    return false;
}

// Copies a string value (without quotes) into out. Simple escapes (\" \\ \/) are decoded.
inline bool get_string(const char* json, const char* key, char* out, size_t out_size) {
    const char* v = find_value(json, key);
    if (v == nullptr || *v != '"' || out_size == 0) {
        return false;
    }
    v++;
    size_t n = 0;
    while (*v != '\0' && *v != '"') {
        char c = *v++;
        if (c == '\\' && *v != '\0') {
            c = *v++;
        }
        if (n + 1 >= out_size) {
            return false;
        }
        out[n++] = c;
    }
    if (*v != '"') {
        return false;
    }
    out[n] = '\0';
    return true;
}

}  // namespace mini_json
