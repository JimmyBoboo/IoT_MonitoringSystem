#pragma once
#include "FreeRTOS.h"
struct MockSem { int count = 0; };
typedef MockSem* SemaphoreHandle_t;
inline SemaphoreHandle_t xSemaphoreCreateBinary() { return new MockSem(); }
inline BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t) { if (s->count > 0) { s->count--; return pdTRUE; } return pdFALSE; }
inline BaseType_t xSemaphoreGive(SemaphoreHandle_t s) { s->count = 1; return pdTRUE; }
