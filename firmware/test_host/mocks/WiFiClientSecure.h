#pragma once
#include "WiFi.h"
class WiFiClientSecure : public WiFiClient { public: void setInsecure() {} void setCACert(const char*) {} };
#include <ctime>
inline void configTime(long, int, const char*, const char*) {}
