#pragma once
#include <cstdint>
#include <vector>
namespace mock { extern std::vector<uint8_t> flash_written; extern bool update_ended, update_aborted; }
class UpdateClass {
public:
    bool begin(size_t size) { size_ = size; mock::flash_written.clear(); return size <= 1310720; }
    size_t write(uint8_t* d, size_t n) { mock::flash_written.insert(mock::flash_written.end(), d, d + n); return n; }
    bool end(bool) { mock::update_ended = mock::flash_written.size() == size_; return mock::update_ended; }
    void abort() { mock::update_aborted = true; }
    const char* errorString() { return "mock error"; }
private:
    size_t size_ = 0;
};
extern UpdateClass Update;
