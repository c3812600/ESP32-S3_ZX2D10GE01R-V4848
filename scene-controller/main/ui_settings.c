#include "ui_settings.h"

#include <stdio.h>
#include <string.h>
#include "lvgl.h"
#include "esp_log.h"

#include "app_config.h"
#include "app_cfg.h"
#include "net_mgr.h"
#include "ui_dial.h"

LV_FONT_DECLARE(font_cn_22);
LV_FONT_DECLARE(font_cn_32);

static const char *TAG = "ui_set";

#define COL_BG        0x0E0E14
#define COL_TEXT      0xF2F2F5
#define COL_TEXT_DIM  0x9A9AA5
#define COL_ROW       0x1A1A22
#define COL_SEL       0x2E6BE6

// All UI strings in DRAM (rodata reads are unreliable on this board).
static char str_title[] = "设置";
static char str_web_cfg[] = "Web 配置";
static char str_sys_status[] = "系统状态";
static char str_calib[] = "屏幕校准";
static char str_reprov[] = "重新配网";
static char str_back[] = "返回";
static char str_mode[] = "模式";
static char str_mode_ap[] = "AP 模式";
static char str_mode_sta[] = "STA 模式";
static char str_wifi[] = "WiFi";
static char str_web_url[] = "浏览器访问";
static char str_web_pass[] = "访问密码";
static char str_mqtt[] = "MQTT";
static char str_server[] = "服务器";
static char str_ip_addr[] = "IP 地址";
static char str_rssi[] = "信号强度";
static char str_fw[] = "固件版本";
static char str_connected[] = "已连接";
static char str_disconnected[] = "未连接";
static char str_connecting[] = "连接中";
static char str_hint_back[] = "按下返回";
static char str_turn_adjust[] = "旋转调整";
static char str_press_done[] = "按下完成";
static char str_x_off[] = "X 偏移";
static char str_y_off[] = "Y 偏移";
static char str_saved[] = "已保存";

typedef enum {
    US_NONE = 0,
    US_MENU,
    US_WEBINFO,
    US_STATUS,
    US_CALIB,
} us_page_t;

static bool s_active;
static int s_page;
static int s_sel;
static int s_calib_axis;          // 0 = X, 1 = Y
static int32_t s_cal_dx, s_cal_dy; // live calibration values

static lv_obj_t *s_scr;
static lv_obj_t *s_toast_lbl;

static lv_obj_t *mk_label(lv_obj_t *parent, const char *txt, const lv_font_t *font,
                          uint32_t color, lv_align_t align, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t *lb = lv_label_create(parent);
    lv_label_set_text_static(lb, txt);
    lv_obj_set_style_text_font(lb, font, 0);
    lv_obj_set_style_text_color(lb, lv_color_hex(color), 0);
    lv_obj_align(lb, align, x, y);
    return lb;
}

static lv_obj_t *mk_row(lv_obj_t *parent, const char *txt, lv_coord_t y, bool selected)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_size(row, 320, 52);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_set_style_bg_color(row, lv_color_hex(selected ? COL_SEL : COL_ROW), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(row, 26, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *lb = lv_label_create(row);
    lv_label_set_text_static(lb, txt);
    lv_obj_set_style_text_font(lb, &font_cn_22, 0);
    lv_obj_set_style_text_color(lb, lv_color_hex(COL_TEXT), 0);
    lv_obj_center(lb);
    return row;
}

static void mk_kv_row(lv_obj_t *parent, const char *key, const char *val, lv_coord_t y)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_size(row, 300, 40);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *k = lv_label_create(row);
    lv_label_set_text_static(k, key);
    lv_obj_set_style_text_font(k, &font_cn_22, 0);
    lv_obj_set_style_text_color(k, lv_color_hex(COL_TEXT_DIM), 0);
    lv_obj_align(k, LV_ALIGN_LEFT_MID, 0, 0);

    lv_obj_t *v = lv_label_create(row);
    lv_label_set_text(v, val);
    lv_obj_set_style_text_font(v, &font_cn_22, 0);
    lv_obj_set_style_text_color(v, lv_color_hex(COL_TEXT), 0);
    lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
    lv_obj_set_width(v, 240);
    lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(v, LV_ALIGN_RIGHT_MID, 0, 0);
}

static void render(void);

static void render_calib(lv_obj_t *root)
{
    mk_label(root, str_calib, &font_cn_32, COL_TEXT, LV_ALIGN_TOP_MID, 0, 40);

    // ring preview: should sit concentric with the round bezel when aligned
    lv_obj_t *ring = lv_obj_create(root);
    lv_obj_set_size(ring, 464, 464);
    lv_obj_align(ring, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(ring, 2, 0);
    lv_obj_set_style_border_color(ring, lv_color_hex(COL_SEL), 0);
    lv_obj_clear_flag(ring, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *ch = lv_obj_create(root);
    lv_obj_set_size(ch, 80, 2);
    lv_obj_align(ch, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(ch, lv_color_hex(COL_SEL), 0);
    lv_obj_set_style_bg_opa(ch, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ch, 0, 0);
    lv_obj_set_style_radius(ch, 1, 0);
    lv_obj_clear_flag(ch, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *cv = lv_obj_create(root);
    lv_obj_set_size(cv, 2, 80);
    lv_obj_align(cv, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(cv, lv_color_hex(COL_SEL), 0);
    lv_obj_set_style_bg_opa(cv, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(cv, 0, 0);
    lv_obj_set_style_radius(cv, 1, 0);
    lv_obj_clear_flag(cv, LV_OBJ_FLAG_SCROLLABLE);

    static char x_buf[24];
    static char y_buf[24];
    snprintf(x_buf, sizeof(x_buf), "%s %c%+d", str_x_off, s_calib_axis == 0 ? '>' : ' ', (int)s_cal_dx);
    snprintf(y_buf, sizeof(y_buf), "%s %c%+d", str_y_off, s_calib_axis == 1 ? '>' : ' ', (int)s_cal_dy);
    mk_label(root, x_buf, &font_cn_22, COL_TEXT, LV_ALIGN_TOP_MID, 0, 96);
    mk_label(root, y_buf, &font_cn_22, COL_TEXT, LV_ALIGN_TOP_MID, 0, 128);

    mk_label(root, str_turn_adjust, &font_cn_22, COL_TEXT_DIM, LV_ALIGN_TOP_MID, 0, 388);
    mk_label(root, str_press_done, &font_cn_22, COL_TEXT_DIM, LV_ALIGN_TOP_MID, 0, 420);
}

static void render(void)
{
    if (!s_scr) {
        return;
    }
    lv_obj_clean(s_scr);

    // all content lives in a root container; its position IS the screen offset
    // (absolute positioning — saving the same values twice can never drift)
    lv_obj_t *root = lv_obj_create(s_scr);
    lv_obj_set_size(root, 480, 480);
    bool calib = (s_page == US_CALIB);
    lv_obj_set_pos(root, (lv_coord_t)(calib ? s_cal_dx : app_cfg_get()->ui_dx),
                   (lv_coord_t)(calib ? s_cal_dy : app_cfg_get()->ui_dy));
    lv_obj_set_style_bg_opa(root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);

    if (s_page == US_MENU) {
        mk_label(root, str_title, &font_cn_32, COL_TEXT, LV_ALIGN_TOP_MID, 0, 56);
        mk_row(root, str_web_cfg, 122, s_sel == 0);
        mk_row(root, str_sys_status, 176, s_sel == 1);
        mk_row(root, str_calib, 230, s_sel == 2);
        mk_row(root, str_reprov, 284, s_sel == 3);
        mk_row(root, str_back, 338, s_sel == 4);
        mk_label(root, str_hint_back, &font_cn_22, COL_TEXT_DIM, LV_ALIGN_TOP_MID, 0, 430);
    } else if (s_page == US_WEBINFO) {
        mk_label(root, str_web_cfg, &font_cn_32, COL_TEXT, LV_ALIGN_TOP_MID, 0, 60);

        net_status_t st;
        net_mgr_get_status(&st);
        bool ap = (net_mgr_get_mode() == NET_MODE_AP);

        static char url_buf[40];
        snprintf(url_buf, sizeof(url_buf), "http://%s", st.ip[0] ? st.ip : (ap ? "192.168.4.1" : "--"));
        static char pass_buf[16];
        snprintf(pass_buf, sizeof(pass_buf), "%s", app_cfg_get()->web_pass);

        mk_kv_row(root, str_mode, ap ? str_mode_ap : str_mode_sta, 116);
        mk_kv_row(root, str_wifi, ap ? net_mgr_ap_name() : app_cfg_get()->wifi_ssid, 166);
        mk_kv_row(root, str_web_url, url_buf, 216);
        mk_kv_row(root, str_web_pass, pass_buf, 266);
        mk_label(root, str_hint_back, &font_cn_22, COL_TEXT_DIM, LV_ALIGN_TOP_MID, 0, 430);
    } else if (s_page == US_STATUS) {
        mk_label(root, str_sys_status, &font_cn_32, COL_TEXT, LV_ALIGN_TOP_MID, 0, 76);

        net_status_t st;
        net_mgr_get_status(&st);
        const char *wtxt = st.wifi == NET_CONN_UP ? str_connected
                         : st.wifi == NET_CONN_CONNECTING ? str_connecting : str_disconnected;
        const char *mtxt = st.mqtt == NET_CONN_UP ? str_connected
                         : st.mqtt == NET_CONN_CONNECTING ? str_connecting : str_disconnected;

        static char ip[20];
        static char rssi[20];
        static char port_s[88];
        static char pass_s[16];
        snprintf(ip, sizeof(ip), "%s", st.ip[0] ? st.ip : "--");
        snprintf(rssi, sizeof(rssi), "%d dBm", (int)st.rssi);
        snprintf(port_s, sizeof(port_s), "%s:%d", app_cfg_get()->mqtt_host, (int)app_cfg_get()->mqtt_port);
        snprintf(pass_s, sizeof(pass_s), "%s", app_cfg_get()->web_pass);

        mk_kv_row(root, str_wifi, wtxt, 118);
        mk_kv_row(root, str_ip_addr, ip, 160);
        mk_kv_row(root, str_web_pass, pass_s, 202);
        mk_kv_row(root, str_rssi, rssi, 244);
        mk_kv_row(root, str_mqtt, mtxt, 286);
        mk_kv_row(root, str_server, port_s, 328);
        mk_kv_row(root, str_fw, APP_FW_VERSION, 370);
        mk_label(root, str_hint_back, &font_cn_22, COL_TEXT_DIM, LV_ALIGN_TOP_MID, 0, 424);
    } else if (s_page == US_CALIB) {
        render_calib(root);
    }

    // toast (shared)
    s_toast_lbl = lv_label_create(root);
    lv_label_set_text_static(s_toast_lbl, str_saved);
    lv_obj_set_style_text_font(s_toast_lbl, &font_cn_32, 0);
    lv_obj_set_style_text_color(s_toast_lbl, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_bg_color(s_toast_lbl, lv_color_hex(0x1E1E28), 0);
    lv_obj_set_style_bg_opa(s_toast_lbl, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_toast_lbl, 26, 0);
    lv_obj_set_style_pad_hor(s_toast_lbl, 30, 0);
    lv_obj_set_style_pad_ver(s_toast_lbl, 14, 0);
    lv_obj_center(s_toast_lbl);
    lv_obj_add_flag(s_toast_lbl, LV_OBJ_FLAG_HIDDEN);
}

// ---- public API ----

void ui_settings_open_page(int page)
{
    if (!s_scr) {
        s_scr = lv_obj_create(NULL);
        lv_obj_set_style_bg_color(s_scr, lv_color_hex(COL_BG), 0);
        lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
        lv_obj_clear_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);
    }
    s_active = true;
    s_page = page == 0 ? US_STATUS : US_CALIB;
    if (s_page == US_CALIB) {
        s_calib_axis = 0;
        s_cal_dx = app_cfg_get()->ui_dx;
        s_cal_dy = app_cfg_get()->ui_dy;
    }
    lv_scr_load(s_scr);
    render();
}

bool ui_settings_active(void)
{
    return s_active;
}

void ui_settings_open_menu(void)
{
    if (!s_scr) {
        s_scr = lv_obj_create(NULL);
        lv_obj_set_style_bg_color(s_scr, lv_color_hex(COL_BG), 0);
        lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
        lv_obj_clear_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);
    }
    s_active = true;
    s_page = US_MENU;
    s_sel = 0;
    lv_scr_load(s_scr);
    render();
}

static void go_up(void)
{
    if (s_page == US_CALIB) {
        // cancel: drop live values, keep the saved offset
        s_cal_dx = app_cfg_get()->ui_dx;
        s_cal_dy = app_cfg_get()->ui_dy;
    }
    s_active = false;
    ui_dial_refresh();
}

void ui_settings_input(const input_evt_t *evt)
{
    if (!s_active) {
        return;
    }

    if (s_page == US_CALIB) {
        if (evt->type == INPUT_EVT_ROTATE) {
            int32_t step = (evt->value > 0) ? 1 : -1;
            if (s_calib_axis == 0) {
                s_cal_dx += step;
            } else {
                s_cal_dy += step;
            }
            render();
        } else if (evt->type == INPUT_EVT_CLICK) {
            if (s_calib_axis == 0) {
                s_calib_axis = 1;
                render();
            } else {
                app_cfg_set_ui_offset(s_cal_dx, s_cal_dy);
                ui_offset_reapply(s_cal_dx, s_cal_dy);
                s_active = false;
                ui_dial_refresh();
            }
        } else if (evt->type == INPUT_EVT_LONG_CLICK) {
            go_up();
        }
        return;
    }

    if (evt->type == INPUT_EVT_ROTATE && s_page == US_MENU) {
        int step = (evt->value > 0) ? 1 : -1;
        int moves = (evt->value > 2 || evt->value < -2) ? 2 : 1;
        for (int k = 0; k < moves; k++) {
            s_sel += step;
            if (s_sel < 0) {
                s_sel = 4;
            } else if (s_sel > 4) {
                s_sel = 0;
            }
        }
        render();
    } else if (evt->type == INPUT_EVT_CLICK) {
        if (s_page == US_MENU) {
            if (s_sel == 0) {
                s_page = US_WEBINFO;
                render();
            } else if (s_sel == 1) {
                s_page = US_STATUS;
                render();
            } else if (s_sel == 2) {
                s_page = US_CALIB;
                s_calib_axis = 0;
                s_cal_dx = app_cfg_get()->ui_dx;
                s_cal_dy = app_cfg_get()->ui_dy;
                render();
            } else if (s_sel == 3) {
                app_cfg_set_wifi("", "");
                net_mgr_enter_ap_mode();
                s_active = false;
                ui_dial_refresh();
            } else {
                s_active = false;
                ui_dial_refresh();
            }
        } else {
            go_up();
        }
    } else if (evt->type == INPUT_EVT_LONG_CLICK) {
        go_up();
    }
}

void ui_settings_tick(void)
{
}
