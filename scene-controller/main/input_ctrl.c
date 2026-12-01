#include "input_ctrl.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"

#include "encoder_ab.h"
#include "qmsd_button.h"

#include "app_config.h"
#include "qmsd_board_pin.h"

static const char *TAG = "input";

static QueueHandle_t s_queue;

static void post_event(input_evt_type_t type, int32_t value)
{
    input_evt_t evt = {.type = type, .value = value};
    if (xQueueSend(s_queue, &evt, 0) != pdTRUE) {
        // drop oldest to keep the newest input responsive
        input_evt_t dump;
        xQueueReceive(s_queue, &dump, 0);
        xQueueSend(s_queue, &evt, 0);
    }
}

static void input_task(void *arg)
{
    // init starts the button scanning task; without it no click events fire
    qmsd_button_config_t config = QMSD_BUTTON_DEFAULT_CONFIG;
    qmsd_button_init(&config);

    btn_handle_t btn = qmsd_button_create_gpio(BOARD_BTN_PIN, 0, NULL);
    qmsd_button_start(btn);

    encoder_ab_init(BOARD_ENCODER_A_PIN, BOARD_ENCODER_B_PIN);
    int16_t last = encoder_ab_get_count();

    for (;;) {
        int16_t now = encoder_ab_get_count();
        int16_t diff = (int16_t)(now - last);
        if (diff) {
            last = now;
            int32_t steps = diff / APP_ENCODER_DIV;
            if (steps != 0) {
                post_event(INPUT_EVT_ROTATE, steps);
            }
        }

        if (qmsd_button_wait_event(btn, BUTTON_SINGLE_CLICK, 0)) {
            post_event(INPUT_EVT_CLICK, 0);
        }
        if (qmsd_button_wait_event(btn, BUTTON_LONG_PRESS_START, 0)) {
            post_event(INPUT_EVT_LONG_CLICK, 0);
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void input_ctrl_start(void)
{
    s_queue = xQueueCreate(16, sizeof(input_evt_t));
    if (xTaskCreatePinnedToCore(input_task, "input", 3072, NULL, 6, NULL, 1) != pdPASS) {
        ESP_LOGE(TAG, "input task create failed");
    }
}

bool input_ctrl_poll(input_evt_t *out)
{
    return xQueueReceive(s_queue, out, 0) == pdTRUE;
}
