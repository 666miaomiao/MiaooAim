#pragma once

#include "esp_err.h"

typedef struct {
    int active_mhz;
    int saved_mhz;
} cpu_freq_state_t;

esp_err_t cpu_freq_init(void);
esp_err_t cpu_freq_get(cpu_freq_state_t *state);
esp_err_t cpu_freq_set(int mhz, cpu_freq_state_t *state);
