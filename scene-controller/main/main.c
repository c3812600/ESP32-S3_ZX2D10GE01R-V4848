#include <stdio.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "qmsd_board.h"
#include "app_config.h"
#include "app_cfg.h"
#include "scene_ctrl.h"
#include "input_ctrl.h"
#include "led_fx.h"
#include "net_mgr.h"
#include "ui_dial.h"
#include "hub_data.h"
#include "web_cfg.h"

static const char *TAG = "main";

// Called by the QMSD GUI framework once LVGL is ready.
void gui_user_init(void)
{
    ui_dial_init();
}

void app_main(void)
{
    ESP_LOGI(TAG, "scene controller %s booting", APP_FW_VERSION);

    gpio_install_isr_service(ESP_INTR_FLAG_SHARED);

    // config must exist before the network stack starts
    app_cfg_init();

    // services that the UI talks to must exist before the UI timer runs
    scene_ctrl_init();
    led_fx_start();
    input_ctrl_start();

    net_mgr_set_scene_cmd_cb(scene_trigger_id);
    net_mgr_set_dev_state_cb(hub_update_dev);
    net_mgr_start();
    web_cfg_start();   // LAN config portal at http://<device-ip>/

    qmsd_board_config_t config = QMSD_BOARD_DEFAULT_CONFIG;
    qmsd_board_init(&config);   // screen + LVGL → gui_user_init()
}
