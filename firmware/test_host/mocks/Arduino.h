#pragma once
// Host mock of the parts of Arduino-ESP32 the firmware uses. Test-only.
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <strings.h>

#define IRAM_ATTR
#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define CHANGE 3

namespace mock {
extern uint32_t now_ms;
extern int pin_level[64];
extern int pin_out[64];
extern void (*isr[64])();
extern std::string serial_out;
extern std::string serial_in;
extern bool echo;
struct Restart {};
}  // namespace mock

inline uint32_t millis() { return mock::now_ms; }
inline void delay(uint32_t ms) { mock::now_ms += ms; }
inline void pinMode(int, int) {}
inline int digitalRead(int p) { return mock::pin_level[p]; }
inline void digitalWrite(int p, int v) { mock::pin_out[p] = v; }
inline int digitalPinToInterrupt(int p) { return p; }
inline void attachInterrupt(int p, void (*f)(), int) { mock::isr[p] = f; }

class String {
public:
    String() {}
    String(const char* s) : s_(s ? s : "") {}
    String(const std::string& s) : s_(s) {}
    String(char c) : s_(1, c) {}
    String(int v) : s_(std::to_string(v)) {}
    String(long v) : s_(std::to_string(v)) {}
    String(unsigned v) : s_(std::to_string(v)) {}
    String(unsigned long v) : s_(std::to_string(v)) {}
    const char* c_str() const { return s_.c_str(); }
    unsigned length() const { return s_.size(); }
    String& operator+=(const String& o) { s_ += o.s_; return *this; }
    String& operator+=(const char* o) { s_ += o; return *this; }
    String& operator+=(char c) { s_ += c; return *this; }
    bool operator==(const char* o) const { return s_ == o; }
    void replace(const char* a, const char* b) {
        size_t pos = 0; const size_t la = strlen(a), lb = strlen(b);
        while ((pos = s_.find(a, pos)) != std::string::npos) { s_.replace(pos, la, b); pos += lb; }
    }
    bool equalsIgnoreCase(const char* o) const { return strcasecmp(s_.c_str(), o) == 0; }
    const std::string& str() const { return s_; }
private:
    std::string s_;
};
inline String operator+(const String& a, const String& b) { String r(a); r += b; return r; }
inline String operator+(const String& a, const char* b) { String r(a); r += b; return r; }
inline String operator+(const char* a, const String& b) { String r(a); r += b; return r; }
inline String operator+(const String& a, int b) { String r(a); r += String(b); return r; }

class SerialClass {
public:
    void begin(unsigned long) {}
    void setTxTimeoutMs(uint32_t) {}
    int printf(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
        char buf[1024];
        va_list ap; va_start(ap, fmt); int n = vsnprintf(buf, sizeof(buf), fmt, ap); va_end(ap);
        out(buf); return n;
    }
    void print(const char* s) { out(s); }
    void println(const char* s) { out(s); out("\n"); }
    void println() { out("\n"); }
    int available() { return static_cast<int>(mock::serial_in.size()); }
    int read() {
        if (mock::serial_in.empty()) return -1;
        int c = static_cast<unsigned char>(mock::serial_in[0]); mock::serial_in.erase(0, 1); return c;
    }
private:
    void out(const char* s) { mock::serial_out += s; if (mock::echo) fputs(s, stdout); }
};
extern SerialClass Serial;

struct EspClass { [[noreturn]] void restart() { throw mock::Restart(); } };
extern EspClass ESP;

typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(x) (void)(x)
#define portEXIT_CRITICAL(x) (void)(x)
