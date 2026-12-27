#pragma once
#include "display_policy.h"

/* Result of a completed foreground action. Persistence failure does not turn
 * an already displayed frame into a display failure. */
typedef struct {
    esp_err_t error;
    unsigned epoch;
    bool mode_saved;
} display_action_result_t;

display_action_result_t display_service_show_mode(int mode);
display_result_t display_service_show_message(void);
