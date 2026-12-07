#pragma once
#include <map>
#include <string>
#include "Arduino.h"
namespace mock {
extern std::map<std::string, std::map<std::string, std::string>> nvs;
}
class Preferences {
public:
    bool begin(const char* ns, bool read_only) {
        if (read_only && mock::nvs.find(ns) == mock::nvs.end()) return false;
        ns_ = ns; mock::nvs[ns_]; return true;
    }
    void end() {}
    void putShort(const char* k, int16_t v) { set(k, std::to_string(v)); }
    void putUShort(const char* k, uint16_t v) { set(k, std::to_string(v)); }
    void putUChar(const char* k, uint8_t v) { set(k, std::to_string(v)); }
    void putString(const char* k, const char* v) { set(k, v); }
    void putString(const char* k, const String& v) { set(k, v.c_str()); }
    int16_t getShort(const char* k, int16_t d) { return has(k) ? (int16_t)std::stoi(get(k)) : d; }
    uint16_t getUShort(const char* k, uint16_t d) { return has(k) ? (uint16_t)std::stoi(get(k)) : d; }
    uint8_t getUChar(const char* k, uint8_t d) { return has(k) ? (uint8_t)std::stoi(get(k)) : d; }
    String getString(const char* k, const char* d) { return has(k) ? String(get(k)) : String(d); }
    bool remove(const char* k) { return mock::nvs[ns_].erase(k) > 0; }
private:
    void set(const char* k, const std::string& v) { mock::nvs[ns_][k] = v; }
    bool has(const char* k) { return mock::nvs[ns_].count(k) > 0; }
    std::string get(const char* k) { return mock::nvs[ns_][k]; }
    std::string ns_;
};
