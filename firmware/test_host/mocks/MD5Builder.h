#pragma once
#include "Arduino.h"
class MD5Builder {
public:
    void begin() {}
    void add(uint8_t*, uint16_t) {}
    void calculate() {}
    String toString() { return String("md5-not-computed-in-mock"); }
};
