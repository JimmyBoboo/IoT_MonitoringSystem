#pragma once

// ESP-NOW keys are written in secrets.h as 32 hexadecimal characters (128 bit), e.g. from
//   python -c "import secrets; print(secrets.token_hex(16))"
// A random hex key is stronger than a readable 16-character phrase.

#include <stddef.h>
#include <stdint.h>
#include <string.h>

constexpr size_t KEY_HEX_LEN = 32;

inline int key_hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Decodes 32 hex characters into 16 bytes. Returns false on a wrong length or character.
inline bool decode_hex_key(const char* hex, uint8_t out[16]) {
    if (hex == nullptr || strlen(hex) != KEY_HEX_LEN) {
        return false;
    }
    for (size_t i = 0; i < 16; i++) {
        const int hi = key_hex_digit(hex[2 * i]);
        const int lo = key_hex_digit(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        out[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    return true;
}
