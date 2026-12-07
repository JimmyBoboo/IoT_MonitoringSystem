#pragma once
// Minimal test helpers for the host tests. Test-only.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "Arduino.h"
#include "esp_now.h"
#include "protocol.h"

extern int g_failures;
extern int g_checks;

#define CHECK(cond)                                                                 \
    do {                                                                            \
        g_checks++;                                                                 \
        if (!(cond)) {                                                              \
            g_failures++;                                                           \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);           \
        }                                                                           \
    } while (0)

#define CHECK_EQ(a, b)                                                              \
    do {                                                                            \
        g_checks++;                                                                 \
        auto va = (a);                                                              \
        auto vb = (b);                                                              \
        if (!(va == vb)) {                                                          \
            g_failures++;                                                           \
            std::printf("  FAIL %s:%d: %s == %s (%lld vs %lld)\n", __FILE__, __LINE__, #a, #b, \
                        (long long)va, (long long)vb);                              \
        }                                                                           \
    } while (0)

#define CHECK_STR(a, b)                                                             \
    do {                                                                            \
        g_checks++;                                                                 \
        std::string va = (a);                                                       \
        std::string vb = (b);                                                       \
        if (va != vb) {                                                             \
            g_failures++;                                                           \
            std::printf("  FAIL %s:%d:\n    got  %s\n    want %s\n", __FILE__, __LINE__, \
                        va.c_str(), vb.c_str());                                    \
        }                                                                           \
    } while (0)

inline bool contains(const std::string& hay, const std::string& needle) {
    return hay.find(needle) != std::string::npos;
}

// Decodes every ESP-NOW frame the code under test has sent so far.
template <typename T>
std::vector<T> sent_as() {
    std::vector<T> out;
    for (const auto& s : mock::espnow_sent) {
        if (s.data.size() == sizeof(T)) {
            T v;
            std::memcpy(&v, s.data.data(), sizeof(T));
            out.push_back(v);
        }
    }
    return out;
}
