#include "ui_settings.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "lvgl.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "app_config.h"
#include "app_cfg.h"
#include "net_mgr.h"
#include "scene_ctrl.h"
#include "ui_scene.h"

LV_FONT_DECLARE(font_cn_22);
LV_FONT_DECLARE(font_cn_32);
LV_FONT_DECLARE(font_cn_52);

static const char *TAG = "ui_set";

#define COL_BG        0x0E0E14
#define COL_TEXT      0xF2F2F5
#define COL_TEXT_DIM  0x9A9AA5
#define COL_ROW       0x1A1A22
#define COL_SEL       0x2E6BE6

// All UI strings in DRAM (rodata reads are unreliable on this board).
static char str_title[] = "设置";
static char str_wifi_menu[] = "WiFi 设置";
static char str_mqtt_menu[] = "MQTT 设置";
static char str_sys_status[] = "系统状态";
static char str_back[] = "返回";
static char str_pick_net[] = "选择网络";
static char str_password[] = "密码";
static char str_scanning[] = "扫描中...";
static char str_no_ap[] = "未发现网络";
static char str_server[] = "服务器地址";
static char str_port[] = "端口";
static char str_save_reconn[] = "保存重连";
static char str_hint_turn[] = "旋转选择 按下输入";
static char str_hint_ok[] = "按下完成";
static char str_hint_del[] = "按下删除";
static char str_hint_in[] = "按下输入";
static char str_hint_conn[] = "按下连接";
static char str_hint_back[] = "按下返回";
static char str_saved[] = "已保存";
static char str_pick_pass[] = "输入密码";
static char str_pick_host[] = "输入地址";
static char str_pick_port[] = "输入端口";
static char str_wifi[] = "WiFi";
static char str_mqtt[] = "MQTT";
static char str_ip_addr[] = "IP 地址";
static char str_rssi[] = "信号强度";
static char str_fw[] = "固件版本";
static char str_connected[] = "已连接";
static char str_disconnected[] = "未连接";
static char str_connecting[] = "连接中";
static char str_ok_entry[] = "OK";
static char str_del_entry[] = "DEL";

static char s_charset[] = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ._-@:/#?!";

typedef enum {
    US_NONE = 0,
    US_MENU,
    US_WIFI,
    US_SSID_LIST,
    US_PICKER,
    US_MQTT,
    US_STATUS,
} us_page_t;

typedef enum {
    PICK_WIFI_PASS = 0,
    PICK_MQTT_HOST,
    PICK_MQTT_PORT,
} us_pick_t;

#define CHARSET_LEN   (sizeof(s_charset) - 1)
#define PICK_OK_IDX   ((int)CHARSET_LEN)
#define PICK_DEL_IDX  ((int)CHARSET_LEN + 1)
#define PICK_ENTRIES  ((int)CHARSET_LEN + 2)

static bool s_active;
static int s_page;
static int s_sel;
static int s_list_top;
static int s_pick_mode;
static int s_char_idx;
static int s_toast_until;
static char s_input[68];
static char s_edit_ssid[36];

static volatile int s_scan_state;   // 0 idle, 1 running, 2 done
static char s_ssids[16][33];
static int s_ssid_num;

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

static void render(void);

static void scan_task(void *arg)
{
    wifi_scan_config_t sc;
    memset(&sc, 0, sizeof(sc));
    s_scan_state = 1;
    esp_wifi_scan_start(&sc, true);
    uint16_t n = 0;
    esp_wifi_scan_get_ap_num(&n);
    if (n > 16) {
        n = 16;
    }
    wifi_ap_record_t aps[16];
    uint16_t m = n;
    if (m) {
        esp_wifi_scan_get_ap_records(&m, aps);
    }
    s_ssid_num = m;
    for (int i = 0; i < m; i++) {
        strncpy(s_ssids[i], (const char *)aps[i].ssid, sizeof(s_ssids[i]) - 1);
        s_ssids[i][sizeof(s_ssids[i]) - 1] = 0;
    }
    s_scan_state = 2;
    vTaskDelete(NULL);
}

static void start_scan(void)
{
    if (s_scan_state == 1) {
        return;
    }
    s_scan_state = 1;
    s_ssid_num = 0;
    s_sel = 0;
    s_list_top = 0;
    xTaskCreatePinnedToCore(scan_task, "wifi_scan", 4096, NULL, 5, NULL, 1);
}

static void picker_start(us_pick_t mode)
{
    s_pick_mode = mode;
    s_char_idx = 0;
    s_input[0] = 0;
    if (mode == PICK_MQTT_PORT) {
        snprintf(s_input, sizeof(s_input), "%d", (int)app_cfg_get()->mqtt_port);
    } else if (mode == PICK_MQTT_HOST) {
        strncpy(s_input, app_cfg_get()->mqtt_host, sizeof(s_input) - 1);
    } else if (mode == PICK_WIFI_PASS) {
        if (strcmp(s_edit_ssid, app_cfg_get()->wifi_ssid) == 0) {
            strncpy(s_input, app_cfg_get()->wifi_pass, sizeof(s_input) - 1);
        }
    }
    s_page = US_PICKER;
    s_sel = 0;
    render();
}

static void picker_done(void)
{
    if (s_pick_mode == PICK_WIFI_PASS) {
        const char *ssid = s_edit_ssid[0] ? s_edit_ssid : app_cfg_get()->wifi_ssid;
        app_cfg_set_wifi(ssid, s_input);
        net_mgr_apply_wifi();
        s_toast_until = (int)(xTaskGetTickCount() * portTICK_PERIOD_MS) + 1500;
        s_page = US_WIFI;
    } else if (s_pick_mode == PICK_MQTT_HOST) {
        app_cfg_set_mqtt(s_input, 0);
        s_toast_until = (int)(xTaskGetTickCount() * portTICK_PERIOD_MS) + 1500;
        s_page = US_MQTT;
    } else if (s_pick_mode == PICK_MQTT_PORT) {
        int32_t port = strtol(s_input, NULL, 10);
        app_cfg_set_mqtt(NULL, port);
        s_toast_until = (int)(xTaskGetTickCount() * portTICK_PERIOD_MS) + 1500;
        s_page = US_MQTT;
    }
    render();
}

static const char *entry_text(int idx)
{
    if (idx == PICK_OK_IDX) {
        return str_ok_entry;
    }
    if (idx == PICK_DEL_IDX) {
        return str_del_entry;
    }
    static char one[2];
    one[0] = s_charset[idx];
    one[1] = 0;
    return one;
}

static void render_picker(void)
{
    const char *title = s_pick_mode == PICK_WIFI_PASS ? str_pick_pass
                     : s_pick_mode == PICK_MQTT_HOST ? str_pick_host : str_pick_port;
    mk_label(s_scr, title, &font_cn_32, COL_TEXT, LV_ALIGN_TOP_MID, 0, 76);

    lv_obj_t *in = mk_label(s_scr, s_input[0] ? s_input : " ", &font_cn_32, COL_TEXT_DIM,
                            LV_ALIGN_TOP_MID, 0, 132);
    lv_label_set_long_mode(in, LV_LABEL_LONG_DOT);
    lv_obj_set_width(in, 360);
    lv_obj_set_style_text_align(in, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *circ = lv_obj_create(s_scr);
    lv_obj_set_size(circ, 140, 140);
    lv_obj_align(circ, LV_ALIGN_TOP_MID, 0, 190);
    lv_obj_set_style_bg_color(circ, lv_color_hex(COL_ROW), 0);
    lv_obj_set_style_bg_opa(circ, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(circ, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(circ, 2, 0);
    lv_obj_set_style_border_color(circ, lv_color_hex(COL_SEL), 0);
    lv_obj_clear_flag(circ, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *ch = lv_label_create(circ);
    lv_label_set_text_static(ch, entry_text(s_char_idx));
    lv_obj_set_style_text_font(ch, &font_cn_52, 0);
    lv_obj_set_style_text_color(ch, lv_color_hex(COL_TEXT), 0);
    lv_obj_center(ch);

    const char *hint = s_char_idx == PICK_OK_IDX ? str_hint_ok
                     : s_char_idx == PICK_DEL_IDX ? str_hint_del : str_hint_in;
    mk_label(s_scr, str_hint_turn, &font_cn_22, COL_TEXT_DIM, LV_ALIGN_TOP_MID, 0, 372);
    mk_label(s_scr, hint, &font_cn_22, COL_TEXT_DIM, LV_ALIGN_TOP_MID, 0, 406);
}

static void render_ssid_list(void)
{
    mk_label(s_scr, str_pick_net, &font_cn_32, COL_TEXT, LV_ALIGN_TOP_MID, 0, 76);
    if (s_scan_state == 1) {
        mk_label(s_scr, str_scanning, &font_cn_22, COL_TEXT_DIM, LV_ALIGN_TOP_MID, 0, 230);
        return;
    }
    if (s_ssid_num == 0) {
        mk_label(s_scr, str_no_ap, &font_cn_22, COL_TEXT_DIM, LV_ALIGN_TOP_MID, 0, 230);
        mk_label(s_scr, str_hint_back, &font_cn_22, COL_TEXT_DIM, LV_ALIGN_TOP_MID, 0, 406);
        return;
    }
    for (int i = 0; i < 4; i++) {
        int idx = s_list_top + i;
        if (idx >= s_ssid_num) {
            break;
        }
        mk_row(s_scr, s_ssids[idx], 136 + i * 58, idx == s_sel);
    }
    mk_label(s_scr, str_hint_conn, &font_cn_22, COL_TEXT_DIM, LV_ALIGN_TOP_MID, 0, 406);
}

static void render_status(void)
{
    mk_label(s_scr, str_sys_status, &font_cn_32, COL_TEXT, LV_ALIGN_TOP_MID, 0, 76);

    net_status_t st;
    net_mgr_get_status(&st);
    const char *wtxt = st.wifi == NET_CONN_UP ? str_connected
                     : st.wifi == NET_CONN_CONNECTING ? str_connecting : str_disconnected;
    const char *mtxt = st.mqtt == NET_CONN_UP ? str_connected
                     : st.mqtt == NET_CONN_CONNECTING ? str_connecting : str_disconnected;

    char ip[20];
    char rssi[20];
    char port_s[88];
    snprintf(ip, sizeof(ip), "%s", st.ip[0] ? st.ip : "--");
    snprintf(rssi, sizeof(rssi), "%d dBm", (int)st.rssi);
    snprintf(port_s, sizeof(port_s), "%s:%d", app_cfg_get()->mqtt_host, (int)app_cfg_get()->mqtt_port);

    static char lb_wifi[24];
    static char lb_mqtt[24];
    static char lb_port[88];
    snprintf(lb_wifi, sizeof(lb_wifi), "WiFi");
    snprintf(lb_mqtt, sizeof(lb_mqtt), "MQTT");
    snprintf(lb_port, sizeof(lb_port), "%s", port_s);

    struct { const char *k; const char *v; } rows[6] = {
        {str_wifi, wtxt},
        {str_ip_addr, ip},
        {str_rssi, rssi},
        {str_mqtt, mtxt},
        {str_server, lb_port},
        {str_fw, APP_FW_VERSION},
    };
    for (int i = 0; i < 6; i++) {
        lv_obj_t *row = lv_obj_create(s_scr);
        lv_obj_set_size(row, 340, 44);
        lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 132 + i * 48);
        lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(row, 0, 0);
        lv_obj_set_style_pad_all(row, 0, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_t *k = lv_label_create(row);
        lv_label_set_text_static(k, rows[i].k);
        lv_obj_set_style_text_font(k, &font_cn_22, 0);
        lv_obj_set_style_text_color(k, lv_color_hex(COL_TEXT_DIM), 0);
        lv_obj_align(k, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_t *v = lv_label_create(row);
        lv_label_set_text(v, rows[i].v);
        lv_obj_set_style_text_font(v, &font_cn_22, 0);
        lv_obj_set_style_text_color(v, lv_color_hex(COL_TEXT), 0);
        lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
        lv_obj_set_width(v, 210);
        lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(v, LV_ALIGN_RIGHT_MID, 0, 0);
    }
    mk_label(s_scr, str_hint_back, &font_cn_22, COL_TEXT_DIM, LV_ALIGN_TOP_MID, 0, 430);
}

static void render(void)
{
    if (!s_scr) {
        return;
    }
    lv_obj_clean(s_scr);

    if (s_page == US_MENU) {
        mk_label(s_scr, str_title, &font_cn_32, COL_TEXT, LV_ALIGN_TOP_MID, 0, 76);
        mk_row(s_scr, str_wifi_menu, 150, s_sel == 0);
        mk_row(s_scr, str_mqtt_menu, 212, s_sel == 1);
        mk_row(s_scr, str_sys_status, 274, s_sel == 2);
        mk_row(s_scr, str_back, 336, s_sel == 3);
        mk_label(s_scr, str_hint_back, &font_cn_22, COL_TEXT_DIM, LV_ALIGN_TOP_MID, 0, 430);
    } else if (s_page == US_WIFI) {
        mk_label(s_scr, str_wifi_menu, &font_cn_32, COL_TEXT, LV_ALIGN_TOP_MID, 0, 76);
        mk_row(s_scr, str_pick_net, 170, s_sel == 0);
        mk_row(s_scr, str_password, 232, s_sel == 1);
        mk_row(s_scr, str_back, 294, s_sel == 2);
        mk_label(s_scr, str_hint_back, &font_cn_22, COL_TEXT_DIM, LV_ALIGN_TOP_MID, 0, 430);
    } else if (s_page == US_MQTT) {
        mk_label(s_scr, str_mqtt_menu, &font_cn_32, COL_TEXT, LV_ALIGN_TOP_MID, 0, 76);
        mk_row(s_scr, str_server, 150, s_sel == 0);
        mk_row(s_scr, str_port, 212, s_sel == 1);
        mk_row(s_scr, str_save_reconn, 274, s_sel == 2);
        mk_row(s_scr, str_back, 336, s_sel == 3);
        mk_label(s_scr, str_hint_back, &font_cn_22, COL_TEXT_DIM, LV_ALIGN_TOP_MID, 0, 430);
    } else if (s_page == US_SSID_LIST) {
        render_ssid_list();
    } else if (s_page == US_PICKER) {
        render_picker();
    } else if (s_page == US_STATUS) {
        render_status();
    }

    // shared toast
    s_toast_lbl = lv_label_create(s_scr);
    lv_label_set_text_static(s_toast_lbl, str_saved);
    lv_obj_set_style_text_font(s_toast_lbl, &font_cn_32, 0);
    lv_obj_set_style_text_color(s_toast_lbl, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_bg_color(s_toast_lbl, lv_color_hex(0x1E1E28), 0);
    lv_obj_set_style_bg_opa(s_toast_lbl, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_toast_lbl, 26, 0);
    lv_obj_set_style_pad_hor(s_toast_lbl, 30, 0);
    lv_obj_set_style_pad_ver(s_toast_lbl, 14, 0);
    lv_obj_center(s_toast_lbl);
    bool toast_on = (int)(xTaskGetTickCount() * portTICK_PERIOD_MS) < s_toast_until;
    if (!toast_on) {
        lv_obj_add_flag(s_toast_lbl, LV_OBJ_FLAG_HIDDEN);
    }
}

// ---- public API ----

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
    if (s_page == US_MENU) {
        s_active = false;
        ui_scene_refresh();
        return;
    }
    if (s_page == US_PICKER) {
        s_page = (s_pick_mode == PICK_WIFI_PASS) ? US_WIFI : US_MQTT;
    } else if (s_page == US_SSID_LIST || s_page == US_WIFI) {
        s_page = US_MENU;
    } else if (s_page == US_MQTT || s_page == US_STATUS) {
        s_page = US_MENU;
    }
    s_sel = 0;
    render();
}

static void menu_click(int sel)
{
    switch (sel) {
    case 0: s_page = US_WIFI; s_sel = 0; render(); break;
    case 1: s_page = US_MQTT; s_sel = 0; render(); break;
    case 2: s_page = US_STATUS; render(); break;
    default: s_active = false; ui_scene_refresh(); break;
    }
}

static void picker_click(void)
{
    if (s_char_idx == PICK_OK_IDX) {
        picker_done();
        return;
    }
    if (s_char_idx == PICK_DEL_IDX) {
        size_t n = strlen(s_input);
        if (n > 0) {
            s_input[n - 1] = 0;
        }
        render();
        return;
    }
    size_t n = strlen(s_input);
    if (n < sizeof(s_input) - 1) {
        s_input[n] = s_charset[s_char_idx];
        s_input[n + 1] = 0;
    }
    render();
}

void ui_settings_input(const input_evt_t *evt)
{
    if (!s_active) {
        return;
    }
    if (evt->type == INPUT_EVT_ROTATE) {
        int step = evt->value > 0 ? 1 : -1;
        if (evt->value > 1 || evt->value < -1) {
            step = (evt->value > 0) ? (evt->value > 2 ? 2 : 1) : (evt->value < -2 ? -2 : -1);
        }
        for (int k = 0; k < (step > 0 ? step : -step); k++) {
            if (s_page == US_PICKER) {
                s_char_idx += (step > 0 ? 1 : -1);
                if (s_char_idx < 0) {
                    s_char_idx = PICK_ENTRIES - 1;
                } else if (s_char_idx >= PICK_ENTRIES) {
                    s_char_idx = 0;
                }
            } else if (s_page == US_SSID_LIST) {
                s_sel += (step > 0 ? 1 : -1);
                if (s_sel < 0) {
                    s_sel = s_ssid_num > 0 ? s_ssid_num - 1 : 0;
                } else if (s_sel >= s_ssid_num) {
                    s_sel = 0;
                }
                if (s_sel < s_list_top) {
                    s_list_top = s_sel;
                } else if (s_sel >= s_list_top + 4) {
                    s_list_top = s_sel - 3;
                }
            } else {
                int count = (s_page == US_MENU || s_page == US_MQTT) ? 4 : 3;
                s_sel += (step > 0 ? 1 : -1);
                if (s_sel < 0) {
                    s_sel = count - 1;
                } else if (s_sel >= count) {
                    s_sel = 0;
                }
            }
        }
        render();
    } else if (evt->type == INPUT_EVT_CLICK) {
        if (s_page == US_MENU) {
            menu_click(s_sel);
        } else if (s_page == US_WIFI) {
            if (s_sel == 0) {
                s_edit_ssid[0] = 0;
                s_page = US_SSID_LIST;
                start_scan();
                render();
            } else if (s_sel == 1) {
                s_edit_ssid[0] = 0;
                picker_start(PICK_WIFI_PASS);
            } else {
                s_page = US_MENU;
                s_sel = 0;
                render();
            }
        } else if (s_page == US_SSID_LIST) {
            if (s_scan_state == 2 && s_ssid_num > 0) {
                strncpy(s_edit_ssid, s_ssids[s_sel], sizeof(s_edit_ssid) - 1);
                picker_start(PICK_WIFI_PASS);
            }
        } else if (s_page == US_PICKER) {
            picker_click();
        } else if (s_page == US_MQTT) {
            if (s_sel == 0) {
                picker_start(PICK_MQTT_HOST);
            } else if (s_sel == 1) {
                picker_start(PICK_MQTT_PORT);
            } else if (s_sel == 2) {
                net_mgr_apply_mqtt();
                s_toast_until = (int)(xTaskGetTickCount() * portTICK_PERIOD_MS) + 1500;
                render();
            } else {
                s_page = US_MENU;
                s_sel = 0;
                render();
            }
        } else if (s_page == US_STATUS) {
            s_page = US_MENU;
            s_sel = 0;
            render();
        }
    } else if (evt->type == INPUT_EVT_LONG_CLICK) {
        go_up();
    }
}

void ui_settings_tick(void)
{
    if (!s_active) {
        return;
    }
    // refresh list once the scan finishes; keep toast state current
    if (s_page == US_SSID_LIST && s_scan_state == 2) {
        static int last_state;
        if (last_state != 2) {
            last_state = 2;
            render();
        }
    } else if (s_page == US_SSID_LIST) {
        static int last_state;
        if (s_scan_state != last_state) {
            last_state = s_scan_state;
            render();
        }
    }
    if (s_toast_lbl) {
        bool toast_on = (int)(xTaskGetTickCount() * portTICK_PERIOD_MS) < s_toast_until;
        if (toast_on && lv_obj_has_flag(s_toast_lbl, LV_OBJ_FLAG_HIDDEN)) {
            render();
        }
    }
}
