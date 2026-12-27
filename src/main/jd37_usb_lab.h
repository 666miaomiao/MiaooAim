#pragma once

#include "esp_err.h"

/* Only linked into the opt-in physical USB lab image. */
esp_err_t jd37_usb_lab_start(void);
