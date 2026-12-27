#pragma once
#include <stdbool.h>

/* Only app_main starts and completes the trial. HTTP reads the state concurrently. */
void ota_boot_begin(void);
bool ota_boot_pending(void);
bool ota_boot_ready(void);
const char *ota_boot_result(void);
bool ota_boot_allow_quick_wake(void);
bool ota_boot_finish(bool local_health_ok);
