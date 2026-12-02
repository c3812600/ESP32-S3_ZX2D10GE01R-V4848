#include "ui_scene.h"

#include <stdio.h>
#include <string.h>
#include "lvgl.h"
#include "esp_log.h"

#include "app_config.h"
#include "app_cfg.h"
#include "scene_ctrl.h"
#include "input_ctrl.h"
#include "net_mgr.h"
#include "led_fx.h"
#include "ui_settings.h"

LV_FONT_DECLARE(font_cn_22);
LV_FONT_DECLARE(font_cn_32);
LV_FONT_DECLARE(font_cn_52);

static const char *TAG = "ui";

#define COL_BG        0x0E0E14
#define COL_TEXT      0xF2F2F5
#define COL_TEXT_DIM  0x9A9AA5
#define COL_DOT_OFF   0x2A2A33

// Circular-safe layout: keep content within radius 228 of screen center (240,240).
#define CARD_DIA      250
#define CARD_CY       232     // card center y
#define CARD_BODY_Y   2

// DRAM-resident strings (rodata reads unreliable on this board)
static char str_wifi[] = "WiFi";
static char str_mqtt[] = "MQTT";
static char str_hint1[] = "旋转选择 按下执行";
static char str_hint2[] = "长按设置";
static char str_toast[] = "场景已执行";
static char str_prov_title[] = "配网模式";
static char str_prov_hint[] = "请连接热点";
static char str_web_url[] = "浏览器访问";

static lv_obj_t *s_scr_main;
static lv_obj_t *s_root_main;
static lv_obj_t *s_root_prov;
static lv_obj_t *s_card;
static lv_obj_t *s_card_body;
static lv_obj_t *s_name;
static lv_obj_t *s_subtitle;
static lv_obj_t *s_dots[8];
static lv_obj_t *s_toast;
static lv_obj_t *s_wifi_dot;
static lv_obj_t *s_mqtt_dot;

static lv_obj_t *s_scr_prov;
static lv_obj_t *s_prov_ap;
static lv_obj_t *s_prov_url;
static lv_obj_t *s_prov_pass;
static bool s_showing_prov;

static char s_prov_ap_buf[32];
static char s_prov_url_buf[40];
static char s_prov_pass_buf[24];

// Offset is absolute: all content lives in a 480x480 root container whose
// position IS the offset. Setting the same values twice is a no-op.
void ui_offset_reapply(int32_t dx, int32_t dy)
{
    if (s_root_main) {
        lv_obj_set_pos(s_root_main, (lv_coord_t)dx, (lv_coord_t)dy);
    }
    if (s_root_prov) {
        lv_obj_set_pos(s_root_prov, (lv_coord_t)dx, (lv_coord_t)dy);
    }
}

static int s_shown_index = -1;
static volatile int s_req_show = -1;
static volatile int s_req_toast = 0;
static volatile int s_req_off_flag;
static volatile int32_t s_req_off_dx, s_req_off_dy;

static void anim_opa_cb(void *var, int32_t v)
{
    lv_obj_set_style_opa((lv_obj_t *)var, (lv_opa_t)v, 0);
}

static void anim_y_cb(void *var, int32_t v)
{
    lv_obj_set_y((lv_obj_t *)var, v);
}

static void fade_rise(lv_obj_t *obj, lv_coord_t base_y)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_values(&a, LV_OPA_TRANSP, LV_OPA_COVER);
    lv_anim_set_time(&a, 180);
    lv_anim_set_exec_cb(&a, anim_opa_cb);
    lv_anim_start(&a);

    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_values(&a, base_y + 12, base_y);
    lv_anim_set_time(&a, 180);
    lv_anim_set_exec_cb(&a, anim_y_cb);
    lv_anim_start(&a);
}

static lv_color_t scene_bg(uint8_t r, uint8_t g, uint8_t b)
{
    return lv_color_make((uint8_t)(16 + r / 5), (uint8_t)(16 + g / 5), (uint8_t)(20 + b / 5));
}

static lv_obj_t *make_pill(lv_obj_t *parent, const char *text, lv_coord_t x,
                           lv_obj_t **dot_out)
{
    lv_obj_t *pill = lv_obj_create(parent);
    lv_obj_set_size(pill, 118, 36);
    lv_obj_align(pill, LV_ALIGN_TOP_MID, x, 64);
    lv_obj_set_style_bg_color(pill, lv_color_hex(0x1A1A22), 0);
    lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(pill, 18, 0);
    lv_obj_set_style_border_width(pill, 0, 0);
    lv_obj_set_style_pad_all(pill, 0, 0);
    lv_obj_clear_flag(pill, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *dot = lv_obj_create(pill);
    lv_obj_set_size(dot, 12, 12);
    lv_obj_align(dot, LV_ALIGN_LEFT_MID, 10, 0);
    lv_obj_set_style_radius(dot, 6, 0);
    lv_obj_set_style_bg_color(dot, lv_color_hex(0x555560), 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(dot, 0, 0);
    lv_obj_clear_flag(dot, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *txt = lv_label_create(pill);
    lv_label_set_text_static(txt, text);
    lv_obj_set_style_text_font(txt, &font_cn_22, 0);
    lv_obj_set_style_text_color(txt, lv_color_hex(COL_TEXT_DIM), 0);
    lv_obj_align(txt, LV_ALIGN_LEFT_MID, 30, 0);

    *dot_out = dot;
    return pill;
}

static lv_obj_t *make_root(lv_obj_t *scr)
{
    lv_obj_t *root = lv_obj_create(scr);
    lv_obj_set_size(root, 480, 480);
    lv_obj_set_pos(root, 0, 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    return root;
}

static void build_main_screen(void)
{
    s_scr_main = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_scr_main, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(s_scr_main, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_scr_main, LV_OBJ_FLAG_SCROLLABLE);

    s_root_main = make_root(s_scr_main);

    // status pills, centered as a pair (inside the circular safe area)
    make_pill(s_root_main, str_wifi, -66, &s_wifi_dot);
    make_pill(s_root_main, str_mqtt, 66, &s_mqtt_dot);

    // center circular card
    s_card = lv_obj_create(s_root_main);
    lv_obj_set_size(s_card, CARD_DIA, CARD_DIA);
    lv_obj_align(s_card, LV_ALIGN_TOP_MID, 0, CARD_CY - CARD_DIA / 2);
    lv_obj_set_style_bg_color(s_card, lv_color_hex(0x17171E), 0);
    lv_obj_set_style_bg_opa(s_card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_card, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(s_card, 2, 0);
    lv_obj_set_style_border_color(s_card, lv_color_hex(0x2A2A33), 0);
    lv_obj_set_style_pad_all(s_card, 0, 0);
    lv_obj_clear_flag(s_card, LV_OBJ_FLAG_SCROLLABLE);

    s_card_body = lv_obj_create(s_card);
    lv_obj_set_size(s_card_body, CARD_DIA - 4, CARD_DIA - 4);
    lv_obj_set_pos(s_card_body, 2, CARD_BODY_Y);
    lv_obj_set_style_bg_opa(s_card_body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_card_body, 0, 0);
    lv_obj_set_style_pad_all(s_card_body, 0, 0);
    lv_obj_clear_flag(s_card_body, LV_OBJ_FLAG_SCROLLABLE);

    s_name = lv_label_create(s_card_body);
    lv_obj_set_style_text_font(s_name, &font_cn_52, 0);
    lv_obj_set_style_text_color(s_name, lv_color_hex(COL_TEXT), 0);
    lv_obj_align(s_name, LV_ALIGN_CENTER, 0, -32);

    s_subtitle = lv_label_create(s_card_body);
    lv_obj_set_style_text_font(s_subtitle, &font_cn_22, 0);
    lv_obj_set_style_text_color(s_subtitle, lv_color_hex(COL_TEXT_DIM), 0);
    lv_obj_align(s_subtitle, LV_ALIGN_CENTER, 0, 38);

    // scene dots row (circular-safe band)
    int n = scene_count();
    if (n > 8) {
        n = 8;
    }
    int spacing = 34;
    int row_w = (n - 1) * spacing;
    for (int i = 0; i < n; i++) {
        s_dots[i] = lv_obj_create(s_root_main);
        lv_obj_set_size(s_dots[i], 12, 12);
        lv_obj_set_style_radius(s_dots[i], 6, 0);
        lv_obj_set_style_bg_color(s_dots[i], lv_color_hex(COL_DOT_OFF), 0);
        lv_obj_set_style_bg_opa(s_dots[i], LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(s_dots[i], 0, 0);
        lv_obj_clear_flag(s_dots[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_align(s_dots[i], LV_ALIGN_TOP_MID, -row_w / 2 + i * spacing, 372);
    }

    lv_obj_t *hint1 = lv_label_create(s_root_main);
    lv_label_set_text_static(hint1, str_hint1);
    lv_obj_set_style_text_font(hint1, &font_cn_22, 0);
    lv_obj_set_style_text_color(hint1, lv_color_hex(COL_TEXT_DIM), 0);
    lv_obj_align(hint1, LV_ALIGN_TOP_MID, 0, 408);

    lv_obj_t *hint2 = lv_label_create(s_root_main);
    lv_label_set_text_static(hint2, str_hint2);
    lv_obj_set_style_text_font(hint2, &font_cn_22, 0);
    lv_obj_set_style_text_color(hint2, lv_color_hex(COL_TEXT_DIM), 0);
    lv_obj_align(hint2, LV_ALIGN_TOP_MID, 0, 438);

    // toast overlay
    s_toast = lv_label_create(s_root_main);
    lv_label_set_text_static(s_toast, str_toast);
    lv_obj_set_style_text_font(s_toast, &font_cn_32, 0);
    lv_obj_set_style_text_color(s_toast, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_bg_color(s_toast, lv_color_hex(0x1E1E28), 0);
    lv_obj_set_style_bg_opa(s_toast, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_toast, 28, 0);
    lv_obj_set_style_pad_hor(s_toast, 32, 0);
    lv_obj_set_style_pad_ver(s_toast, 16, 0);
    lv_obj_align(s_toast, LV_ALIGN_TOP_MID, 0, 210);
    lv_obj_set_style_opa(s_toast, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
}

static void build_provision_screen(void)
{
    s_scr_prov = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_scr_prov, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(s_scr_prov, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_scr_prov, LV_OBJ_FLAG_SCROLLABLE);

    s_root_prov = make_root(s_scr_prov);

    lv_obj_t *title = lv_label_create(s_root_prov);
    lv_label_set_text_static(title, str_prov_title);
    lv_obj_set_style_text_font(title, &font_cn_52, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(COL_TEXT), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 118);

    lv_obj_t *hint = lv_label_create(s_root_prov);
    lv_label_set_text_static(hint, str_prov_hint);
    lv_obj_set_style_text_font(hint, &font_cn_22, 0);
    lv_obj_set_style_text_color(hint, lv_color_hex(COL_TEXT_DIM), 0);
    lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 192);

    s_prov_ap = lv_label_create(s_root_prov);
    lv_obj_set_style_text_font(s_prov_ap, &font_cn_32, 0);
    lv_obj_set_style_text_color(s_prov_ap, lv_color_hex(COL_TEXT), 0);
    lv_obj_align(s_prov_ap, LV_ALIGN_TOP_MID, 0, 232);

    lv_obj_t *url_lbl = lv_label_create(s_root_prov);
    lv_label_set_text_static(url_lbl, str_web_url);
    lv_obj_set_style_text_font(url_lbl, &font_cn_22, 0);
    lv_obj_set_style_text_color(url_lbl, lv_color_hex(COL_TEXT_DIM), 0);
    lv_obj_align(url_lbl, LV_ALIGN_TOP_MID, 0, 306);

    s_prov_url = lv_label_create(s_root_prov);
    lv_obj_set_style_text_font(s_prov_url, &font_cn_22, 0);
    lv_obj_set_style_text_color(s_prov_url, lv_color_hex(COL_TEXT), 0);
    lv_obj_align(s_prov_url, LV_ALIGN_TOP_MID, 0, 338);

    s_prov_pass = lv_label_create(s_root_prov);
    lv_obj_set_style_text_font(s_prov_pass, &font_cn_22, 0);
    lv_obj_set_style_text_color(s_prov_pass, lv_color_hex(COL_TEXT), 0);
    lv_obj_align(s_prov_pass, LV_ALIGN_TOP_MID, 0, 384);
}

static void show_mode_screen(bool force)
{
    bool prov = (net_mgr_get_mode() == NET_MODE_AP);
    if (!force && prov == s_showing_prov) {
        return;
    }
    s_showing_prov = prov;
    if (prov) {
        snprintf(s_prov_ap_buf, sizeof(s_prov_ap_buf), "%s", net_mgr_ap_name());
        snprintf(s_prov_url_buf, sizeof(s_prov_url_buf), "http://192.168.4.1");
        snprintf(s_prov_pass_buf, sizeof(s_prov_pass_buf), "访问密码 %s", app_cfg_get()->web_pass);
        lv_label_set_text(s_prov_ap, s_prov_ap_buf);
        lv_label_set_text(s_prov_url, s_prov_url_buf);
        lv_label_set_text(s_prov_pass, s_prov_pass_buf);
        lv_scr_load(s_scr_prov);
    } else {
        lv_scr_load(s_scr_main);
        ui_scene_show(scene_index());
    }
}

// ---- public (LVGL thread) ----

void ui_scene_show(int index)
{
    const scene_def_t *s = scene_get(index);
    if (!s) {
        return;
    }
    s_shown_index = index;

    lv_label_set_text(s_name, s->name);
    lv_label_set_text(s_subtitle, s->subtitle);
    lv_obj_set_style_bg_color(s_card, scene_bg(s->r, s->g, s->b), 0);
    lv_obj_set_style_border_color(s_card, lv_color_make(s->r / 2, s->g / 2, s->b / 2), 0);

    for (int i = 0; i < scene_count() && i < 8; i++) {
        if (i == index) {
            lv_obj_set_style_bg_color(s_dots[i], lv_color_make(s->r, s->g, s->b), 0);
            lv_obj_set_size(s_dots[i], 22, 12);
        } else {
            lv_obj_set_style_bg_color(s_dots[i], lv_color_hex(COL_DOT_OFF), 0);
            lv_obj_set_size(s_dots[i], 12, 12);
        }
    }

    fade_rise(s_card_body, CARD_BODY_Y);
}

static void toast_hide_cb(lv_timer_t *t)
{
    (void)t;
    lv_obj_add_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_opa(s_toast, LV_OPA_TRANSP, 0);
}

void ui_scene_toast_executed(void)
{
    lv_obj_clear_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_toast);
    lv_anim_set_values(&a, LV_OPA_TRANSP, LV_OPA_COVER);
    lv_anim_set_time(&a, 140);
    lv_anim_set_exec_cb(&a, anim_opa_cb);
    lv_anim_start(&a);
    lv_timer_t *t = lv_timer_create(toast_hide_cb, 1100, NULL);
    lv_timer_set_repeat_count(t, 1);
}

void ui_scene_refresh(void)
{
    show_mode_screen(true);
}

void ui_scene_req_show(int index)
{
    s_req_show = index;
}

void ui_scene_req_toast(void)
{
    s_req_toast = 1;
}

void ui_scene_req_offset(int32_t dx, int32_t dy)
{
    s_req_off_dx = dx;
    s_req_off_dy = dy;
    s_req_off_flag = 1;
}

// ---- timer: apply requests + input routing ----

static void update_net_dots(void)
{
    net_status_t st;
    net_mgr_get_status(&st);

    static int last_wifi = -1, last_mqtt = -1;
    if ((int)st.wifi != last_wifi) {
        last_wifi = (int)st.wifi;
        lv_obj_set_style_bg_color(s_wifi_dot,
            st.wifi == NET_CONN_UP ? lv_color_hex(0x2ECC71)
            : st.wifi == NET_CONN_CONNECTING ? lv_color_hex(0xF39C12) : lv_color_hex(0x555560), 0);
    }
    if ((int)st.mqtt != last_mqtt) {
        last_mqtt = (int)st.mqtt;
        lv_obj_set_style_bg_color(s_mqtt_dot,
            st.mqtt == NET_CONN_UP ? lv_color_hex(0x2ECC71)
            : st.mqtt == NET_CONN_CONNECTING ? lv_color_hex(0xF39C12) : lv_color_hex(0x555560), 0);
    }
}

static void handle_main_input(const input_evt_t *evt)
{
    if (s_showing_prov) {
        // provisioning screen: only long press opens settings
        if (evt->type == INPUT_EVT_LONG_CLICK) {
            ui_settings_open_menu();
        }
        return;
    }
    if (evt->type == INPUT_EVT_ROTATE) {
        scene_select(scene_index() + (int)evt->value);
        ui_scene_show(scene_index());
    } else if (evt->type == INPUT_EVT_CLICK) {
        scene_trigger(scene_index());
    } else if (evt->type == INPUT_EVT_LONG_CLICK) {
        ui_settings_open_menu();
    }
}

static void ui_timer_cb(lv_timer_t *t)
{
    (void)t;

    // thread-safe requests (e.g. MQTT-triggered scene)
    int req = s_req_show;
    if (req >= 0) {
        s_req_show = -1;
        if (!ui_settings_active() && (req != s_shown_index)) {
            ui_scene_show(req);
        }
    }
    if (s_req_toast) {
        s_req_toast = 0;
        ui_scene_toast_executed();
    }
    if (s_req_off_flag) {
        s_req_off_flag = 0;
        ui_offset_reapply(s_req_off_dx, s_req_off_dy);
    }

    if (ui_settings_active()) {
        input_evt_t evt;
        while (input_ctrl_poll(&evt)) {
            ui_settings_input(&evt);
        }
        ui_settings_tick();
        return;
    }

    input_evt_t evt;
    while (input_ctrl_poll(&evt)) {
        handle_main_input(&evt);
    }
    show_mode_screen(false);
    update_net_dots();
}

void ui_scene_init(void)
{
    build_main_screen();
    build_provision_screen();

    // apply the saved screen-alignment offset (absolute root positioning)
    ui_offset_reapply(app_cfg_get()->ui_dx, app_cfg_get()->ui_dy);

    show_mode_screen(true);

    const scene_def_t *cur = scene_current();
    ui_scene_show(scene_index());
    led_fx_set_scene_color(cur->r, cur->g, cur->b);

    lv_timer_create(ui_timer_cb, 20, NULL);
    ESP_LOGI(TAG, "UI ready");
}
