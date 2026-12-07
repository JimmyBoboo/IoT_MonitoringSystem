#pragma once
#include <string>
#include <vector>
#include "WiFi.h"
namespace mock {
extern std::string http_last_url, http_last_post;
extern std::vector<std::string> http_posts, http_urls;
extern std::string http_attr_body;      // response to /attributes
extern std::vector<uint8_t> http_firmware;  // response to /firmware
extern size_t http_stream_pos;
extern int http_code;
}
class HTTPClient {
public:
    void setTimeout(uint32_t) {}
    bool begin(WiFiClient& c, const String& url) { client_ = &c; url_ = url.str(); mock::http_last_url = url_; mock::http_urls.push_back(url_); return true; }
    void addHeader(const char*, const char*) {}
    int GET() { mock::http_stream_pos = 0; return mock::http_code; }
    int POST(const String& body) { mock::http_last_post = body.str(); mock::http_posts.push_back(body.str()); return mock::http_code; }
    String getString() { return String(mock::http_attr_body); }
    int getSize() { return url_.find("/firmware") != std::string::npos ? (int)mock::http_firmware.size() : -1; }
    WiFiClient* getStreamPtr() { return client_; }
    bool connected() { return true; }
    void end() {}
private:
    WiFiClient* client_ = nullptr;
    std::string url_;
};
