#pragma once
#include <cstring>
#include <deque>
#include <vector>
#include "FreeRTOS.h"
struct MockQueue { size_t item; size_t cap; std::deque<std::vector<uint8_t>> q; };
typedef MockQueue* QueueHandle_t;
inline QueueHandle_t xQueueCreate(size_t len, size_t item) { return new MockQueue{item, len, {}}; }
inline BaseType_t xQueueSend(QueueHandle_t h, const void* p, TickType_t) {
    if (h->q.size() >= h->cap) return pdFALSE;
    const uint8_t* b = static_cast<const uint8_t*>(p); h->q.emplace_back(b, b + h->item); return pdTRUE;
}
inline BaseType_t xQueueReceive(QueueHandle_t h, void* p, TickType_t) {
    if (h->q.empty()) return pdFALSE;
    memcpy(p, h->q.front().data(), h->item); h->q.pop_front(); return pdTRUE;
}
