#include "display_service.h"
#include "display_mode.h"
#include "message_board.h"
#include "button.h"
#include "power_mgr.h"

display_action_result_t display_service_show_mode(int mode)
{
    display_action_result_t result = {0};
    result.error = display_mode_show_request(mode, &result.epoch);
    if (result.error == ESP_OK &&
        display_policy_publish_mode_if_current(mode, result.epoch, button_set_current_mode)) {
        result.mode_saved = power_mgr_try_save_mode(mode, result.epoch) == ESP_OK;
    }
    return result;
}

display_result_t display_service_show_message(void)
{
    unsigned epoch = 0;
    esp_err_t error = message_board_show_queued(&epoch);
    return epoch ? message_board_wait_result(epoch) :
                   (display_result_t){DISPLAY_RESULT_ERROR, error};
}
