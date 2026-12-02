#include "scene_ctrl.h"

#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/gpio.h"

#include "app_config.h"
#include "net_mgr.h"
#include "led_fx.h"
#include "ui_scene.h"

static const char *TAG = "scene";

// Scene strings live in DRAM (.data): rodata reads are unreliable on this board.
#define SCENE_NUM 6
static char s_ids[SCENE_NUM][8] = {"home", "away", "cinema", "sleep", "wake", "guest"};
static char s_names[SCENE_NUM][16] = {"回家", "离家", "影院", "睡眠", "起床", "会客"};
static char s_subs[SCENE_NUM][20] = {"温馨灯光", "全屋关闭", "观影模式", "安静就寝", "美好一天", "欢迎光临"};

static const scene_def_t SCENES[SCENE_NUM] = {
    {s_ids[0], s_names[0], s_subs[0], 255, 140, 66},
    {s_ids[1], s_names[1], s_subs[1], 74,  144, 217},
    {s_ids[2], s_names[2], s_subs[2], 155, 89,  208},
    {s_ids[3], s_names[3], s_subs[3], 92,  107, 192},
    {s_ids[4], s_names[4], s_subs[4], 255, 179, 0},
    {s_ids[5], s_names[5], s_subs[5], 46,  204, 113},
};

static volatile int s_index = 0;
static esp_timer_handle_t s_motor_timer;

static void motor_off_cb(void *arg)
{
    gpio_set_level(APP_MOTOR_GPIO, 0);
}

static void motor_pulse(void)
{
    gpio_set_level(APP_MOTOR_GPIO, 1);
    esp_timer_start_once(s_motor_timer, APP_MOTOR_PULSE_MS * 1000ULL);
}

void scene_ctrl_init(void)
{
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << APP_MOTOR_GPIO,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
    gpio_set_level(APP_MOTOR_GPIO, 0);

    const esp_timer_create_args_t targs = {
        .callback = motor_off_cb,
        .name = "motor_off",
    };
    esp_timer_create(&targs, &s_motor_timer);
}

int scene_count(void)
{
    return (int)SCENE_NUM;
}

const scene_def_t *scene_get(int index)
{
    if (index < 0 || index >= (int)SCENE_NUM) {
        return NULL;
    }
    return &SCENES[index];
}

const scene_def_t *scene_current(void)
{
    return &SCENES[s_index];
}

int scene_index(void)
{
    return s_index;
}

void scene_select(int index)
{
    int n = (int)SCENE_NUM;
    index %= n;
    if (index < 0) {
        index += n;
    }
    s_index = index;
    led_fx_set_scene_color(SCENES[index].r, SCENES[index].g, SCENES[index].b);
}

int scene_find(const char *id)
{
    if (!id) {
        return -1;
    }
    for (int i = 0; i < (int)SCENE_NUM; i++) {
        if (strcmp(SCENES[i].id, id) == 0) {
            return i;
        }
    }
    return -1;
}

void scene_trigger(int index)
{
    if (index < 0 || index >= (int)SCENE_NUM) {
        return;
    }
    // debounce: ignore the same scene re-triggered within 300ms (echo / key bounce)
    static int s_last_idx = -1;
    static int64_t s_last_us;
    int64_t now = esp_timer_get_time();
    if (index == s_last_idx && (now - s_last_us) < 300000LL) {
        return;
    }
    s_last_idx = index;
    s_last_us = now;

    s_index = index;
    const scene_def_t *s = &SCENES[index];
    ESP_LOGI(TAG, "trigger scene %s (%s)", s->id, s->name);

    net_mgr_publish_scene(s->id);
    led_fx_set_scene_color(s->r, s->g, s->b);
    led_fx_burst(s->r, s->g, s->b);
    motor_pulse();
    ui_scene_req_show(index);
    ui_scene_req_toast();
}

void scene_trigger_id(const char *id)
{
    int idx = scene_find(id);
    if (idx < 0) {
        ESP_LOGW(TAG, "unknown scene id: %s", id ? id : "(null)");
        return;
    }
    scene_trigger(idx);
}
