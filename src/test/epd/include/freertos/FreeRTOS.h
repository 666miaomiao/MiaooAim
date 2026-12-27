#pragma once
#include <stdint.h>
typedef uint32_t TickType_t;
extern unsigned fake_tick_ms;
#define pdMS_TO_TICKS(ms) ((ms) / fake_tick_ms)
#define pdTICKS_TO_MS(ticks) ((ticks) * fake_tick_ms)
#define portMAX_DELAY UINT32_MAX
#define pdTRUE 1
