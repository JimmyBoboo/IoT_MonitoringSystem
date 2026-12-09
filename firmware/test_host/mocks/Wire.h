#pragma once
#include <cstdint>
#include <deque>
#include <vector>
namespace mock {
extern bool i2c_present;      // SHT30 answers at 0x44
extern float sht_temp, sht_hum;
extern bool sht_busy, sht_bad_crc;
}
class TwoWire {
public:
    void begin(int, int) {}
    void beginTransmission(uint8_t) { tx_.clear(); }
    void write(uint8_t b) { tx_.push_back(b); }
    uint8_t endTransmission();
    int requestFrom(int addr, int n);
    int read() { if (rx_.empty()) return -1; int v = rx_.front(); rx_.pop_front(); return v; }
private:
    std::vector<uint8_t> tx_;
    std::vector<uint8_t> last_cmd_;
    std::deque<uint8_t> rx_;
};
extern TwoWire Wire;
