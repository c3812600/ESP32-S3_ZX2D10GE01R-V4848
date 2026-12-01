#include "led_fx.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "led_strip.h"
#include "app_config.h"

static const char *TAG = "led_fx";

static led_strip_t *s_strip;

static volatile uint8_t s_scene_r = 255, s_scene_g = 140, s_scene_b = 66;
static volatile bool s_wifi_up, s_mqtt_up;
static volatile uint32_t s_burst_until_ms;
static volatile uint8_t s_burst_r, s_burst_g, s_burst_b;

static void set_all(uint8_t r, uint8_t g, uint8_t b)
{
    for (int i = 0; i < APP_LED_NUM; i++) {
        s_strip->set_pixel(s_strip, i, r, g, b);
    }
    s_strip->refresh(s_strip, 100);
}

static void led_task(void *arg)
{
    uint32_t phase = 0;
    for (;;) {
        uint32_t now = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);

        if (now < s_burst_until_ms) {
            // trigger burst: bright full ring in scene color
            uint32_t left = s_burst_until_ms - now;
            uint8_t gain = left > 255 ? 255 : (uint8_t)left;
            set_all((uint8_t)(s_burst_r * gain / 255),
                    (uint8_t)(s_burst_g * gain / 255),
                    (uint8_t)(s_burst_b * gain / 255));
        } else {
            // idle breathing ring; color encodes network state
            uint8_t r, g, b;
            if (!s_wifi_up) {
                r = 30; g = 60; b = 160;            // blue: wifi connecting
            } else if (!s_mqtt_up) {
                r = 180; g = 90; b = 0;             // orange: mqtt down
            } else {
                r = s_scene_r; g = s_scene_g; b = s_scene_b;
            }
            // triangle breathe 0..255 over ~1.6s
            uint32_t t = (phase / 30) % 100;
            uint32_t amp = t < 50 ? t * 2 : (100 - t) * 2;
            uint8_t level = (uint8_t)(30 + amp * 70 / 100);
            set_all((uint8_t)(r * level / 255),
                    (uint8_t)(g * level / 255),
                    (uint8_t)(b * level / 255));
            phase++;
        }
        vTaskDelay(pdMS_TO_TICKS(33));
    }
}

void led_fx_start(void)
{
    s_strip = led_strip_init(APP_LED_RMT_CHANNEL, APP_LED_GPIO, APP_LED_NUM);
    if (!s_strip) {
        ESP_LOGE(TAG, "led strip init failed");
        return;
    }
    set_all(0, 0, 0);
    if (xTaskCreatePinnedToCore(led_task, "led_fx", 3072, NULL, 3, NULL, 1) != pdPASS) {
        ESP_LOGE(TAG, "led task create failed");
    }
}

void led_fx_set_scene_color(uint8_t r, uint8_t g, uint8_t b)
{
    s_scene_r = r;
    s_scene_g = g;
    s_scene_b = b;
}

void led_fx_burst(uint8_t r, uint8_t g, uint8_t b)
{
    s_burst_r = r;
    s_burst_g = g;
    s_burst_b = b;
    s_burst_until_ms = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS) + 600;
}

void led_fx_set_net(bool wifi_up, bool mqtt_up)
{
    s_wifi_up = wifi_up;
    s_mqtt_up = mqtt_up;
}
