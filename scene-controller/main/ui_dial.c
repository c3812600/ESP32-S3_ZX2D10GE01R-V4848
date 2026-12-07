#include "ui_dial.h"

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "lvgl.h"
#include "esp_log.h"

#include "app_config.h"
#include "app_cfg.h"
#include "scene_ctrl.h"
#include "input_ctrl.h"
#include "net_mgr.h"
#include "led_fx.h"
#include "ui_settings.h"
#include "hub_data.h"
#include "icons.h"

LV_FONT_DECLARE(font_cn_16);
LV_FONT_DECLARE(font_cn_22);
LV_FONT_DECLARE(font_cn_32);

static const char *TAG = "dial";

// palette (matches the HTML design)
#define COL_BG      0x0B1012
#define COL_S1      0x121A1D
#define COL_S2      0x1A2528
#define COL_INK     0xF2F4E9
#define COL_MUTED   0x8B9A98
#define COL_LINE    0x2B383A
#define COL_CYAN    0x62E6D4
#define COL_AMBER   0xF2B85B
#define COL_CORAL   0xE57A70

#define CX          240
#define CY          240
#define RING_R      150

typedef enum { CONN_LOADING = 0, CONN_OK, CONN_SYNC, CONN_DOWN } conn_t;

// ---- state ----
static int s_level = 1;          // 1..3
static int s_cat = 0;
static int s_dev = 0;
static int s_opt = 1;
static int s_sheet = 0;          // 0 none, 1 quick, 2 settings
static int s_sheet_sel = 0;
static int s_conn_cache = -1;

static lv_obj_t *s_scr;
static lv_obj_t *s_scr_prov;
static lv_obj_t *s_root;      // content root: its position IS the screen offset
static lv_obj_t *s_root_prov;
static volatile int s_off_req_flag;
static volatile int32_t s_off_req_dx, s_off_req_dy;
static bool s_prov_shown;

// dial widgets
static lv_obj_t *s_arc_bg, *s_arc_fg;
static lv_obj_t *s_title_icon, *s_title_name, *s_eyebrow;
static lv_obj_t *s_status_dot, *s_status, *s_status_meta;
static lv_obj_t *s_ring[4];
static lv_obj_t *s_ring_icon[4], *s_ring_name[4], *s_ring_sub[4];
static lv_obj_t *s_center_btn, *s_center_lbl;
static lv_obj_t *s_hint, *s_progress;
static lv_obj_t *s_rule, *s_summary;
static lv_obj_t *s_toast;
static lv_timer_t *s_toast_timer;

// DRAM strings
static char s_home_hub[] = "家庭中枢 / HOME HUB";
static char s_hint_sel[] = "旋转选择 · 按下确认";
static char s_hint_back[] = "旋转选择 · 长按返回";
static char s_hint_adj[] = "旋转调节 · 长按返回";
static char s_enter[] = "进入";
static char s_enter_adj[] = "进入调节";
static char s_power_on[] = "开启";
static char s_power_off[] = "关闭";
static char s_conn_loading[] = "正在连接";
static char s_conn_ok[] = "已连接";
static char s_conn_sync[] = "正在连接";
static char s_conn_down[] = "连接中断";
static char s_meta_loading[] = "正在连接家庭网络";
static char s_meta_sync[] = "正在同步设备状态";
static char s_on[] = "开启";
static char s_off[] = "关闭";
static char s_quick_title[] = "快捷面板 QUICK";
static char s_settings_title[] = "设置 SETTINGS";
static char s_close[] = "关闭";
static char s_back[] = "返回";
static char s_sys[] = "系统";
static char s_set_lbl[] = "设置";
static char s_scene_toast[32];
static char s_status_buf[48];
static char s_meta_buf[64];
static char s_progress_buf[64];
static char s_summary_buf[48];
static char s_compact_buf[48];
static char s_val_buf[24];

// quick sheet rows: 6 scenes + settings entry
static char s_sheet_names[7][24];
// settings sheet rows
static char s_set_rows[4][24] = {"系统状态", "屏幕校准", "重新配网", "返回"};
static char s_set_hints[4][16] = {"网络 · 密码", "X / Y 偏移", "热点模式", ""};

static lv_obj_t *s_sheet_bg, *s_sheet_title, *s_sheet_rows[8];
static lv_obj_t *s_sheet_row_lbl[8], *s_sheet_row_hint[8], *s_sheet_row_icon[8];
static lv_obj_t *s_sheet_div;

// provisioning
static lv_obj_t *s_prov_ap, *s_prov_url, *s_prov_pass;
static char s_prov_ap_buf[32], s_prov_url_buf[40], s_prov_pass_buf[24];

static void anim_opa_cb(void *var, int32_t v)
{
    lv_obj_set_style_opa((lv_obj_t *)var, (lv_opa_t)v, 0);
}

static lv_color_t cc(uint32_t hex)
{
    return lv_color_hex(hex);
}

static int wrap_idx(int i, int n)
{
    i %= n;
    return i < 0 ? i + n : i;
}

// place child of the screen at an angle on the ring (deg, 0=right, -90=top)
static void ring_pos(lv_obj_t *obj, int idx, int sel, int n)
{
    int k = wrap_idx(idx - sel, n);
    double ang = (-90.0 - k * (360.0 / n)) * 3.14159265 / 180.0;
    lv_obj_set_pos(obj, (lv_coord_t)(CX + RING_R * cos(ang)) - lv_obj_get_width(obj) / 2,
                   (lv_coord_t)(CY + RING_R * sin(ang)) - lv_obj_get_height(obj) / 2);
}

// ---- toast ----
static void toast_hide_cb(lv_timer_t *t)
{
    (void)t;
    lv_obj_add_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
    lv_timer_del(s_toast_timer);
    s_toast_timer = NULL;
}

static void toast_show(const char *msg, int tone)
{
    if (!s_toast) {
        return;
    }
    lv_label_set_text(s_toast, msg);
    lv_obj_set_style_text_color(s_toast, cc(tone == 1 ? COL_AMBER : tone == 2 ? COL_CORAL : COL_CYAN), 0);
    lv_obj_clear_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_toast);
    lv_anim_set_values(&a, LV_OPA_TRANSP, LV_OPA_COVER);
    lv_anim_set_time(&a, 150);
    lv_anim_set_exec_cb(&a, anim_opa_cb);
    lv_anim_start(&a);
    if (s_toast_timer) {
        lv_timer_del(s_toast_timer);
    }
    s_toast_timer = lv_timer_create(toast_hide_cb, 1400, NULL);
    lv_timer_set_repeat_count(s_toast_timer, 1);
}

// ---- connection status ----
static conn_t conn_state(void)
{
    if (net_mgr_get_mode() == NET_MODE_AP) {
        return CONN_DOWN;
    }
    net_status_t st;
    net_mgr_get_status(&st);
    if (st.wifi != NET_CONN_UP) {
        return CONN_LOADING;
    }
    if (st.mqtt != NET_CONN_UP) {
        return CONN_SYNC;
    }
    return CONN_OK;
}

static void update_conn(void)
{
    conn_t c = conn_state();
    if (c == s_conn_cache) {
        return;
    }
    s_conn_cache = c;

    const char *label = s_conn_ok;
    uint32_t tone = COL_CYAN;
    switch (c) {
    case CONN_LOADING: label = s_conn_loading; tone = COL_MUTED; break;
    case CONN_SYNC:    label = s_conn_sync;    tone = COL_AMBER; break;
    case CONN_DOWN:    label = s_conn_down;    tone = COL_CORAL; break;
    default: break;
    }
    lv_label_set_text(s_status, label);
    lv_obj_set_style_bg_color(s_status_dot, cc(tone), 0);
    lv_obj_set_style_text_color(s_status, cc(c == CONN_OK ? COL_INK : tone), 0);

    if (c == CONN_OK) {
        snprintf(s_meta_buf, sizeof(s_meta_buf), "%d 个设备在线 · %d 个场景可用",
                 hub_online_count(), scene_count());
    } else if (c == CONN_SYNC) {
        snprintf(s_meta_buf, sizeof(s_meta_buf), "%s", s_meta_sync);
    } else if (c == CONN_DOWN) {
        snprintf(s_meta_buf, sizeof(s_meta_buf), "%d 个设备状态可能不是最新", hub_online_count());
    } else {
        snprintf(s_meta_buf, sizeof(s_meta_buf), "%s", s_meta_loading);
    }
    lv_label_set_text(s_status_meta, s_meta_buf);

    // breathing pulse on the big status while connecting
    lv_anim_del(s_status, anim_opa_cb);
    if (c == CONN_LOADING || c == CONN_SYNC) {
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, s_status);
        lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_40);
        lv_anim_set_time(&a, 900);
        lv_anim_set_playback_time(&a, 900);
        lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
        lv_anim_set_exec_cb(&a, anim_opa_cb);
        lv_anim_start(&a);
    } else {
        lv_obj_set_style_opa(s_status, LV_OPA_COVER, 0);
    }
}

// ---- level render ----
static void render_title(void)
{
    const hub_cat_t *cat = hub_cat(s_cat);
    const char *name = cat->name;
    const void *icon = NULL;
    uint32_t ic = COL_CYAN;

    if (s_level == 1) {
        icon = s_cat == 0 ? (const void *)&ic_bulb : s_cat == 1 ? (const void *)&ic_snow
             : s_cat == 2 ? (const void *)&ic_blinds : (const void *)&ic_door;
    } else if (s_level == 2) {
        icon = s_cat == 0 ? (const void *)&ic_bulb : s_cat == 1 ? (const void *)&ic_snow
             : (const void *)&ic_blinds;
        name = cat->devs[s_dev].name;
    } else {
        icon = s_cat == 0 ? (const void *)&ic_bulb : s_cat == 1 ? (const void *)&ic_snow
             : (const void *)&ic_blinds;
        name = cat->devs[s_dev].name;
        ic = COL_MUTED;
    }
    lv_img_set_src(s_title_icon, icon);
    lv_obj_set_style_img_recolor(s_title_icon, cc(ic), 0);
    lv_obj_set_style_img_recolor_opa(s_title_icon, LV_OPA_COVER, 0);
    lv_label_set_text(s_title_name, name);
}

static void render_ring(void)
{
    for (int j = 0; j < 4; j++) {
        lv_obj_add_flag(s_ring[j], LV_OBJ_FLAG_HIDDEN);
    }
    if (s_level == 3) {
        // slider mode: value lives in the top arc + summary, no ring items
        return;
    }

    if (s_level == 1) {
        for (int j = 0; j < 4; j++) {
            if (j == s_cat) {
                continue;   // selected one is the big title
            }
            lv_obj_clear_flag(s_ring[j], LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_y(s_ring_name[j], 32);
            const hub_cat_t *c2 = hub_cat(j);
            lv_label_set_text(s_ring_name[j], c2->name);
            lv_img_set_src(s_ring_icon[j],
                j == 0 ? (const void *)&ic_bulb : j == 1 ? (const void *)&ic_snow
                : j == 2 ? (const void *)&ic_blinds : (const void *)&ic_door);
            lv_obj_clear_flag(s_ring_icon[j], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_ring_sub[j], LV_OBJ_FLAG_HIDDEN);
            ring_pos(s_ring[j], j, s_cat, 4);
        }
        return;
    }

    // level 2: devices of this category
    const hub_cat_t *cat = hub_cat(s_cat);
    for (int j = 0; j < cat->dev_num; j++) {
        if (j == s_dev) {
            continue;
        }
        lv_obj_clear_flag(s_ring[j], LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_ring_name[j], cat->devs[j].name);
        lv_obj_set_y(s_ring_name[j], 6);
        lv_obj_add_flag(s_ring_icon[j], LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_ring_sub[j], cat->devs[j].on ? s_on : s_off);
        lv_obj_set_y(s_ring_sub[j], 30);
        lv_obj_clear_flag(s_ring_sub[j], LV_OBJ_FLAG_HIDDEN);
        ring_pos(s_ring[j], j, s_dev, cat->dev_num);
    }
}

static void render_level(void)
{
    render_title();
    render_ring();

    if (s_level == 1) {
        lv_obj_clear_flag(s_eyebrow, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_status_dot, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_status, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_status_meta, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_rule, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_summary, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_size(s_center_btn, 96, 96);
        lv_obj_align(s_center_btn, LV_ALIGN_TOP_MID, 0, 214);
        lv_label_set_text_static(s_center_lbl, s_enter);
        lv_obj_set_style_text_font(s_center_lbl, &font_cn_22, 0);
        lv_label_set_text_static(s_hint, s_hint_sel);
        snprintf(s_progress_buf, sizeof(s_progress_buf), "层级 1 / 3 · %d / %d", s_cat + 1, 4);
    } else if (s_level == 2) {
        lv_obj_add_flag(s_eyebrow, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_status_dot, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_status, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_status_meta, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_rule, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_summary, LV_OBJ_FLAG_HIDDEN);
        const hub_cat_t *cat = hub_cat(s_cat);
        int on = 0;
        for (int i = 0; i < cat->dev_num; i++) {
            if (cat->devs[i].on) {
                on++;
            }
        }
        snprintf(s_summary_buf, sizeof(s_summary_buf), "%d 开 · %d 关", on, cat->dev_num - on);
        lv_label_set_text(s_summary, s_summary_buf);
        lv_obj_set_size(s_center_btn, 80, 80);
        lv_obj_align(s_center_btn, LV_ALIGN_TOP_MID, 0, 222);
        lv_label_set_text_static(s_center_lbl, s_enter_adj);
        lv_obj_set_style_text_font(s_center_lbl, &font_cn_16, 0);
        lv_label_set_text_static(s_hint, s_hint_back);
        snprintf(s_progress_buf, sizeof(s_progress_buf), "层级 2 / 3 · %d / %d", s_dev + 1, cat->dev_num);
    } else {
        lv_obj_add_flag(s_eyebrow, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_status_dot, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_status, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_status_meta, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_rule, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_summary, LV_OBJ_FLAG_HIDDEN);
        const hub_cat_t *cat = hub_cat(s_cat);
        const hub_dev_t *d = &cat->devs[s_dev];
        snprintf(s_summary_buf, sizeof(s_summary_buf), "%s %d%%", cat->detail_key, (int)d->val);
        lv_label_set_text(s_summary, s_summary_buf);
        lv_obj_set_style_text_color(s_summary, cc(d->on ? COL_INK : COL_LINE), 0);
        lv_obj_set_size(s_center_btn, 80, 80);
        lv_obj_align(s_center_btn, LV_ALIGN_TOP_MID, 0, 222);
        lv_label_set_text_static(s_center_lbl, d->on ? s_power_off : s_power_on);
        lv_obj_set_style_text_font(s_center_lbl, &font_cn_22, 0);
        lv_obj_set_style_text_color(s_center_lbl, cc(d->on ? COL_CYAN : COL_MUTED), 0);
        lv_label_set_text_static(s_hint, s_hint_adj);
        snprintf(s_progress_buf, sizeof(s_progress_buf), "层级 3 / 3 · %d%%", (int)cat->devs[s_dev].val);
    }
    lv_label_set_text(s_progress, s_progress_buf);
    lv_arc_set_range(s_arc_fg, 0, s_level == 1 ? 3 : s_level == 2 ? hub_cat(s_cat)->dev_num - 1 : 100);
    lv_arc_set_value(s_arc_fg, s_level == 1 ? s_cat : s_level == 2 ? s_dev : (int)hub_cat(s_cat)->devs[s_dev].val);
}


// ---- quick / settings sheet ----
static void sheet_render(void)
{
    if (!s_sheet) {
        lv_obj_add_flag(s_sheet_bg, LV_OBJ_FLAG_HIDDEN);
        render_level();
        return;
    }
    lv_obj_clear_flag(s_sheet_bg, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_eyebrow, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_status_dot, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_status, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_status_meta, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text_static(s_sheet_title, s_sheet == 1 ? s_quick_title : s_settings_title);

    int n = s_sheet == 1 ? 7 : 4;
    for (int i = 0; i < 8; i++) {
        if (i < n) {
            lv_obj_clear_flag(s_sheet_rows[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_sheet_rows[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    lv_obj_add_flag(s_sheet_div, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < 8; i++) {
        lv_label_set_text(s_sheet_row_lbl[i], "");
        lv_label_set_text(s_sheet_row_hint[i], "");
    }

    if (s_sheet == 1) {
        for (int i = 0; i < 6; i++) {
            const scene_def_t *sc = scene_get(i);
            lv_label_set_text(s_sheet_row_lbl[i], sc->name);
            lv_img_set_src(s_sheet_row_icon[i], (const void *)&ic_home);
            lv_obj_set_style_img_recolor(s_sheet_row_icon[i],
                cc(i == s_sheet_sel ? COL_CYAN : COL_MUTED), 0);
        }
        lv_label_set_text_static(s_sheet_row_lbl[6], s_set_lbl);
        lv_label_set_text_static(s_sheet_row_hint[6], s_sys);
        lv_img_set_src(s_sheet_row_icon[6], (const void *)&ic_gear);
        lv_obj_set_style_img_recolor(s_sheet_row_icon[6],
            cc(s_sheet_sel == 6 ? COL_CYAN : COL_MUTED), 0);
        lv_obj_clear_flag(s_sheet_div, LV_OBJ_FLAG_HIDDEN);
        for (int i = 0; i < 7; i++) {
            lv_obj_set_style_bg_opa(s_sheet_rows[i], i == s_sheet_sel ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
            lv_obj_set_style_text_color(s_sheet_row_lbl[i], cc(i == s_sheet_sel ? COL_INK : COL_MUTED), 0);
        }
    } else {
        static const void *ic_set[4] = { &ic_info, &ic_target, &ic_refresh, &ic_back };
        for (int i = 0; i < 4; i++) {
            lv_label_set_text(s_sheet_row_lbl[i], s_set_rows[i]);
            lv_label_set_text(s_sheet_row_hint[i], s_set_hints[i]);
            lv_img_set_src(s_sheet_row_icon[i], ic_set[i]);
            lv_obj_set_style_img_recolor(s_sheet_row_icon[i],
                cc(i == s_sheet_sel ? COL_CYAN : COL_MUTED), 0);
            lv_obj_set_style_bg_opa(s_sheet_rows[i], i == s_sheet_sel ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
            lv_obj_set_style_text_color(s_sheet_row_lbl[i], cc(i == s_sheet_sel ? COL_INK : COL_MUTED), 0);
        }
    }
}

// ---- input dispatch ----
static void dispatch(const input_evt_t *e)
{
    if (ui_settings_active()) {
        ui_settings_input(e);
        return;
    }

    if (s_sheet) {
        if (e->type == INPUT_EVT_ROTATE) {
            int n = s_sheet == 1 ? 7 : 4;
            int step = e->value > 0 ? -1 : 1;
            int moves = (e->value > 2 || e->value < -2) ? 2 : 1;
            for (int k = 0; k < moves; k++) {
                s_sheet_sel = wrap_idx(s_sheet_sel + step, n);
            }
            sheet_render();
        } else if (e->type == INPUT_EVT_CLICK) {
            if (s_sheet == 1) {
                if (s_sheet_sel >= 6) {
                    s_sheet = 2;
                    s_sheet_sel = 0;
                } else {
                    scene_trigger(s_sheet_sel);
                    s_sheet = 0;
                }
            } else {
                if (s_sheet_sel == 0) {
                    ui_settings_open_page(0);   // 系统状态 (merged with web info)
                } else if (s_sheet_sel == 1) {
                    ui_settings_open_page(1);   // 屏幕校准
                } else if (s_sheet_sel == 2) {
                    app_cfg_set_wifi("", "");
                    net_mgr_enter_ap_mode();
                    s_sheet = 0;
                    ui_dial_refresh();
                } else {
                    s_sheet = 1;
                    s_sheet_sel = 0;
                }
            }
            sheet_render();
        } else if (e->type == INPUT_EVT_LONG_CLICK) {
            if (s_sheet == 2) {
                s_sheet = 1;
                s_sheet_sel = 6;
            } else {
                s_sheet = 0;
            }
            sheet_render();
        }
        return;
    }

    // provisioning screen: only long press (open panel)
    if (net_mgr_get_mode() == NET_MODE_AP) {
        if (e->type == INPUT_EVT_LONG_CLICK) {
            s_sheet = 1;
            s_sheet_sel = 0;
            lv_scr_load(s_scr);
            render_level();
            sheet_render();
        }
        return;
    }

    if (e->type == INPUT_EVT_ROTATE) {
        int step = e->value > 0 ? -1 : 1;
        int moves = (e->value > 2 || e->value < -2) ? 2 : 1;
        for (int k = 0; k < moves; k++) {
            if (s_level == 1) {
                s_cat = wrap_idx(s_cat + step, 4);
            } else if (s_level == 2) {
                s_dev = wrap_idx(s_dev + step, hub_cat(s_cat)->dev_num);
            } else {
                int v = (int)hub_cat(s_cat)->devs[s_dev].val + step * 5;
                if (v < 0) {
                    v = 0;
                }
                if (v > 100) {
                    v = 100;
                }
                hub_set_dev_val(s_cat, s_dev, (int16_t)v);
            }
        }
        render_level();
    } else if (e->type == INPUT_EVT_CLICK) {
        if (s_level == 1) {
            if (hub_cat_is_scene(s_cat)) {
                s_sheet = 1;
                s_sheet_sel = 0;
                sheet_render();
            } else {
                s_level = 2;
                s_dev = 0;
                render_level();
            }
        } else if (s_level == 2) {
            s_level = 3;
            render_level();
        } else {
            hub_set_dev_on(s_cat, s_dev, !hub_cat(s_cat)->devs[s_dev].on);
            render_level();
        }
    } else if (e->type == INPUT_EVT_LONG_CLICK) {
        if (s_level == 3) {
            s_level = 2;
        } else if (s_level == 2) {
            s_level = 1;
        } else {
            s_sheet = 1;
            s_sheet_sel = 0;
            sheet_render();
        }
        render_level();
    }
}

// ---- widgets ----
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

static void build_dial(void)
{
    s_scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_scr, cc(COL_BG), 0);
    lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);
    s_root = make_root(s_scr);

    // decorative top arc + progress arc
    s_arc_bg = lv_arc_create(s_root);
    lv_obj_set_size(s_arc_bg, 420, 420);
    lv_obj_align(s_arc_bg, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_opa(s_arc_bg, LV_OPA_TRANSP, 0);
    lv_obj_set_style_arc_color(s_arc_bg, cc(COL_LINE), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(s_arc_bg, 2, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_arc_bg, cc(COL_LINE), LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_arc_bg, 2, LV_PART_MAIN);
    lv_arc_set_bg_angles(s_arc_bg, 205, 335);
    lv_arc_set_angles(s_arc_bg, 205, 335);
    lv_obj_clear_flag(s_arc_bg, LV_OBJ_FLAG_CLICKABLE);

    s_arc_fg = lv_arc_create(s_root);
    lv_obj_set_size(s_arc_fg, 420, 420);
    lv_obj_align(s_arc_fg, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_opa(s_arc_fg, LV_OPA_TRANSP, 0);
    lv_obj_set_style_arc_width(s_arc_fg, 3, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_arc_fg, cc(COL_LINE), LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_arc_fg, 3, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_arc_fg, cc(COL_CYAN), LV_PART_INDICATOR);
    lv_arc_set_bg_angles(s_arc_fg, 205, 335);
    lv_arc_set_angles(s_arc_fg, 205, 205);
    lv_arc_set_range(s_arc_fg, 0, 3);
    lv_arc_set_value(s_arc_fg, 0);
    lv_obj_clear_flag(s_arc_fg, LV_OBJ_FLAG_CLICKABLE);

    // back glyph (top-left) and menu affordance (top-right)
    lv_obj_t *back = lv_img_create(s_root);
    lv_img_set_src(back, (const void *)&ic_back);
    lv_obj_set_style_img_recolor(back, cc(COL_MUTED), 0);
    lv_obj_set_style_img_recolor_opa(back, LV_OPA_COVER, 0);
    lv_obj_align(back, LV_ALIGN_TOP_MID, -172, 34);
    lv_obj_t *menu = lv_obj_create(s_root);
    lv_obj_set_size(menu, 34, 34);
    lv_obj_align(menu, LV_ALIGN_TOP_MID, 172, 32);
    lv_obj_set_style_bg_opa(menu, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(menu, 17, 0);
    lv_obj_set_style_border_width(menu, 1, 0);
    lv_obj_set_style_border_color(menu, cc(COL_LINE), 0);
    lv_obj_clear_flag(menu, LV_OBJ_FLAG_SCROLLABLE);
    for (int i = 0; i < 3; i++) {
        lv_obj_t *bar = lv_obj_create(menu);
        lv_obj_set_size(bar, 14, 2);
        lv_obj_align(bar, LV_ALIGN_CENTER, 0, -5 + i * 5);
        lv_obj_set_style_bg_color(bar, cc(COL_MUTED), 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(bar, 1, 0);
        lv_obj_set_style_border_width(bar, 0, 0);
        lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    }

    // title block
    s_title_icon = lv_img_create(s_root);
    lv_obj_align(s_title_icon, LV_ALIGN_TOP_MID, 0, 40);
    s_title_name = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_title_name, &font_cn_32, 0);
    lv_obj_set_style_text_color(s_title_name, cc(COL_INK), 0);
    lv_obj_align(s_title_name, LV_ALIGN_TOP_MID, 0, 78);
    s_eyebrow = lv_label_create(s_root);
    lv_label_set_text_static(s_eyebrow, s_home_hub);
    lv_obj_set_style_text_font(s_eyebrow, &font_cn_16, 0);
    lv_obj_set_style_text_color(s_eyebrow, cc(COL_MUTED), 0);
    lv_obj_align(s_eyebrow, LV_ALIGN_TOP_MID, 0, 118);

    // connection status
    s_status_dot = lv_obj_create(s_root);
    lv_obj_set_size(s_status_dot, 10, 10);
    lv_obj_set_style_radius(s_status_dot, 5, 0);
    lv_obj_set_style_bg_color(s_status_dot, cc(COL_CYAN), 0);
    lv_obj_set_style_bg_opa(s_status_dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_status_dot, 0, 0);
    lv_obj_align(s_status_dot, LV_ALIGN_TOP_MID, -74, 162);
    lv_obj_clear_flag(s_status_dot, LV_OBJ_FLAG_SCROLLABLE);
    s_status = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_status, &font_cn_32, 0);
    lv_obj_set_style_text_color(s_status, cc(COL_INK), 0);
    lv_obj_align(s_status, LV_ALIGN_TOP_MID, 8, 144);
    s_status_meta = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_status_meta, &font_cn_16, 0);
    lv_obj_set_style_text_color(s_status_meta, cc(COL_MUTED), 0);
    lv_obj_align(s_status_meta, LV_ALIGN_TOP_MID, 0, 187);

    // rule + summary (levels 2/3)
    s_rule = lv_obj_create(s_root);
    lv_obj_set_size(s_rule, 140, 1);
    lv_obj_set_style_bg_color(s_rule, cc(COL_LINE), 0);
    lv_obj_set_style_bg_opa(s_rule, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_rule, 0, 0);
    lv_obj_align(s_rule, LV_ALIGN_TOP_MID, 0, 140);
    lv_obj_clear_flag(s_rule, LV_OBJ_FLAG_SCROLLABLE);
    s_summary = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_summary, &font_cn_22, 0);
    lv_obj_set_style_text_color(s_summary, cc(COL_MUTED), 0);
    lv_obj_align(s_summary, LV_ALIGN_TOP_MID, 0, 152);

    // ring items (4)
    for (int j = 0; j < 4; j++) {
        s_ring[j] = lv_obj_create(s_root);
        lv_obj_set_size(s_ring[j], 112, 64);
        lv_obj_set_style_bg_opa(s_ring[j], LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(s_ring[j], 0, 0);
        lv_obj_set_style_pad_all(s_ring[j], 0, 0);
        lv_obj_clear_flag(s_ring[j], LV_OBJ_FLAG_SCROLLABLE);
        s_ring_icon[j] = lv_img_create(s_ring[j]);
        lv_obj_set_style_img_recolor(s_ring_icon[j], cc(COL_MUTED), 0);
        lv_obj_set_style_img_recolor_opa(s_ring_icon[j], LV_OPA_COVER, 0);
        lv_obj_align(s_ring_icon[j], LV_ALIGN_TOP_MID, 0, 0);
        s_ring_name[j] = lv_label_create(s_ring[j]);
        lv_obj_set_style_text_font(s_ring_name[j], &font_cn_16, 0);
        lv_obj_set_style_text_color(s_ring_name[j], cc(COL_MUTED), 0);
        lv_obj_align(s_ring_name[j], LV_ALIGN_TOP_MID, 0, 32);
        s_ring_sub[j] = lv_label_create(s_ring[j]);
        lv_obj_set_style_text_font(s_ring_sub[j], &font_cn_16, 0);
        lv_obj_set_style_text_color(s_ring_sub[j], cc(COL_LINE), 0);
        lv_obj_align(s_ring_sub[j], LV_ALIGN_TOP_MID, 0, 46);
    }

    // center button
    s_center_btn = lv_obj_create(s_root);
    lv_obj_set_size(s_center_btn, 96, 96);
    lv_obj_align(s_center_btn, LV_ALIGN_TOP_MID, 0, 214);
    lv_obj_set_style_bg_opa(s_center_btn, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(s_center_btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(s_center_btn, 1, 0);
    lv_obj_set_style_border_color(s_center_btn, cc(COL_CYAN), 0);
    lv_obj_clear_flag(s_center_btn, LV_OBJ_FLAG_SCROLLABLE);
    s_center_lbl = lv_label_create(s_center_btn);
    lv_obj_set_style_text_color(s_center_lbl, cc(COL_CYAN), 0);
    lv_obj_set_style_text_font(s_center_lbl, &font_cn_22, 0);
    lv_obj_center(s_center_lbl);

    // hint + progress
    s_hint = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_hint, &font_cn_16, 0);
    lv_obj_set_style_text_color(s_hint, cc(COL_MUTED), 0);
    lv_obj_align(s_hint, LV_ALIGN_TOP_MID, 0, 336);
    s_progress = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_progress, &font_cn_16, 0);
    lv_obj_set_style_text_color(s_progress, cc(COL_LINE), 0);
    lv_obj_align(s_progress, LV_ALIGN_TOP_MID, 0, 424);

    // sheet
    s_sheet_bg = lv_obj_create(s_root);
    lv_obj_set_size(s_sheet_bg, 260, 272);
    lv_obj_align(s_sheet_bg, LV_ALIGN_TOP_MID, 0, 178);
    lv_obj_set_style_bg_color(s_sheet_bg, cc(COL_S1), 0);
    lv_obj_set_style_bg_opa(s_sheet_bg, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_sheet_bg, 18, 0);
    lv_obj_set_style_border_width(s_sheet_bg, 0, 0);
    lv_obj_set_style_border_side(s_sheet_bg, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_pad_all(s_sheet_bg, 10, 0);
    lv_obj_clear_flag(s_sheet_bg, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_sheet_bg, LV_OBJ_FLAG_HIDDEN);

    s_sheet_title = lv_label_create(s_sheet_bg);
    lv_obj_set_style_text_font(s_sheet_title, &font_cn_22, 0);
    lv_obj_set_style_text_color(s_sheet_title, cc(COL_INK), 0);
    lv_obj_align(s_sheet_title, LV_ALIGN_TOP_LEFT, 6, 4);

    s_sheet_div = lv_obj_create(s_sheet_bg);
    lv_obj_set_size(s_sheet_div, 220, 1);
    lv_obj_set_style_bg_color(s_sheet_div, cc(COL_LINE), 0);
    lv_obj_set_style_bg_opa(s_sheet_div, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_sheet_div, 0, 0);
    lv_obj_align(s_sheet_div, LV_ALIGN_TOP_MID, 0, 216);
    lv_obj_clear_flag(s_sheet_div, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_sheet_div, LV_OBJ_FLAG_HIDDEN);

    for (int i = 0; i < 8; i++) {
        s_sheet_rows[i] = lv_obj_create(s_sheet_bg);
        lv_obj_set_size(s_sheet_rows[i], 236, 28);
        lv_obj_align(s_sheet_rows[i], LV_ALIGN_TOP_LEFT, 2, 36 + i * 30);
        lv_obj_set_style_bg_color(s_sheet_rows[i], cc(COL_S2), 0);
        lv_obj_set_style_bg_opa(s_sheet_rows[i], LV_OPA_TRANSP, 0);
        lv_obj_set_style_radius(s_sheet_rows[i], 8, 0);
        lv_obj_set_style_border_width(s_sheet_rows[i], 0, 0);
        lv_obj_set_style_pad_all(s_sheet_rows[i], 0, 0);
        lv_obj_clear_flag(s_sheet_rows[i], LV_OBJ_FLAG_SCROLLABLE);
        s_sheet_row_icon[i] = lv_img_create(s_sheet_rows[i]);
        lv_img_set_zoom(s_sheet_row_icon[i], 128);
        lv_obj_set_style_img_recolor_opa(s_sheet_row_icon[i], LV_OPA_COVER, 0);
        lv_obj_align(s_sheet_row_icon[i], LV_ALIGN_LEFT_MID, 8, 0);
        s_sheet_row_lbl[i] = lv_label_create(s_sheet_rows[i]);
        lv_obj_set_style_text_font(s_sheet_row_lbl[i], &font_cn_16, 0);
        lv_obj_set_style_text_color(s_sheet_row_lbl[i], cc(COL_MUTED), 0);
        lv_obj_align(s_sheet_row_lbl[i], LV_ALIGN_LEFT_MID, 38, 0);
        s_sheet_row_hint[i] = lv_label_create(s_sheet_rows[i]);
        lv_obj_set_style_text_font(s_sheet_row_hint[i], &font_cn_16, 0);
        lv_obj_set_style_text_color(s_sheet_row_hint[i], cc(COL_LINE), 0);
        lv_label_set_long_mode(s_sheet_row_hint[i], LV_LABEL_LONG_DOT);
        lv_obj_set_width(s_sheet_row_hint[i], 110);
        lv_obj_set_style_text_align(s_sheet_row_hint[i], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(s_sheet_row_hint[i], LV_ALIGN_RIGHT_MID, -6, 0);
    }

    // toast
    s_toast = lv_label_create(s_root);
    lv_obj_set_style_text_font(s_toast, &font_cn_32, 0);
    lv_obj_set_style_text_color(s_toast, cc(COL_CYAN), 0);
    lv_obj_set_style_bg_color(s_toast, cc(COL_S1), 0);
    lv_obj_set_style_bg_opa(s_toast, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_toast, 24, 0);
    lv_obj_set_style_pad_hor(s_toast, 28, 0);
    lv_obj_set_style_pad_ver(s_toast, 14, 0);
    lv_obj_align(s_toast, LV_ALIGN_TOP_MID, 0, 190);
    lv_obj_add_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
}

static void build_provision(void)
{
    s_scr_prov = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_scr_prov, cc(COL_BG), 0);
    lv_obj_set_style_bg_opa(s_scr_prov, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_scr_prov, LV_OBJ_FLAG_SCROLLABLE);
    s_root_prov = make_root(s_scr_prov);

    lv_obj_t *title = lv_label_create(s_root_prov);
    lv_label_set_text_static(title, "配网模式");
    lv_obj_set_style_text_font(title, &font_cn_32, 0);
    lv_obj_set_style_text_color(title, cc(COL_INK), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 118);

    lv_obj_t *hint = lv_label_create(s_root_prov);
    lv_label_set_text_static(hint, "请连接热点");
    lv_obj_set_style_text_font(hint, &font_cn_16, 0);
    lv_obj_set_style_text_color(hint, cc(COL_MUTED), 0);
    lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 176);

    s_prov_ap = lv_label_create(s_root_prov);
    lv_obj_set_style_text_font(s_prov_ap, &font_cn_32, 0);
    lv_obj_set_style_text_color(s_prov_ap, cc(COL_CYAN), 0);
    lv_obj_align(s_prov_ap, LV_ALIGN_TOP_MID, 0, 208);

    lv_obj_t *url_lbl = lv_label_create(s_root_prov);
    lv_label_set_text_static(url_lbl, "浏览器访问");
    lv_obj_set_style_text_font(url_lbl, &font_cn_16, 0);
    lv_obj_set_style_text_color(url_lbl, cc(COL_MUTED), 0);
    lv_obj_align(url_lbl, LV_ALIGN_TOP_MID, 0, 288);

    s_prov_url = lv_label_create(s_root_prov);
    lv_obj_set_style_text_font(s_prov_url, &font_cn_22, 0);
    lv_obj_set_style_text_color(s_prov_url, cc(COL_INK), 0);
    lv_obj_align(s_prov_url, LV_ALIGN_TOP_MID, 0, 316);

    s_prov_pass = lv_label_create(s_root_prov);
    lv_obj_set_style_text_font(s_prov_pass, &font_cn_22, 0);
    lv_obj_set_style_text_color(s_prov_pass, cc(COL_INK), 0);
    lv_obj_align(s_prov_pass, LV_ALIGN_TOP_MID, 0, 356);

    lv_obj_t *hint2 = lv_label_create(s_root_prov);
    lv_label_set_text_static(hint2, "长按设置");
    lv_obj_set_style_text_font(hint2, &font_cn_16, 0);
    lv_obj_set_style_text_color(hint2, cc(COL_LINE), 0);
    lv_obj_align(hint2, LV_ALIGN_TOP_MID, 0, 420);
}

// ---- timer ----
static void tick_cb(lv_timer_t *t)
{
    (void)t;
    if (s_off_req_flag) {
        s_off_req_flag = 0;
        ui_offset_reapply(s_off_req_dx, s_off_req_dy);
    }
    update_conn();

    // switch between dial and provisioning screen on mode change
    bool prov = (net_mgr_get_mode() == NET_MODE_AP);
    if (prov != s_prov_shown) {
        s_prov_shown = prov;
        if (prov) {
            snprintf(s_prov_ap_buf, sizeof(s_prov_ap_buf), "%s", net_mgr_ap_name());
            snprintf(s_prov_url_buf, sizeof(s_prov_url_buf), "http://192.168.4.1");
            snprintf(s_prov_pass_buf, sizeof(s_prov_pass_buf), "访问密码 %s", app_cfg_get()->web_pass);
            lv_label_set_text(s_prov_ap, s_prov_ap_buf);
            lv_label_set_text(s_prov_url, s_prov_url_buf);
            lv_label_set_text(s_prov_pass, s_prov_pass_buf);
            lv_scr_load(s_scr_prov);
        } else {
            lv_scr_load(s_scr);
            render_level();
        }
    }

    input_evt_t e;
    while (input_ctrl_poll(&e)) {
        dispatch(&e);
    }
}

// ---- public ----
void ui_dial_init(void)
{
    icons_init();
    build_dial();
    build_provision();
    for (int i = 0; i < 6; i++) {
        snprintf(s_sheet_names[i], sizeof(s_sheet_names[i]), "%s", scene_get(i)->name);
    }
    s_prov_shown = (net_mgr_get_mode() == NET_MODE_AP);
    if (s_prov_shown) {
        snprintf(s_prov_ap_buf, sizeof(s_prov_ap_buf), "%s", net_mgr_ap_name());
        snprintf(s_prov_url_buf, sizeof(s_prov_url_buf), "http://192.168.4.1");
        snprintf(s_prov_pass_buf, sizeof(s_prov_pass_buf), "访问密码 %s", app_cfg_get()->web_pass);
        lv_label_set_text(s_prov_ap, s_prov_ap_buf);
        lv_label_set_text(s_prov_url, s_prov_url_buf);
        lv_label_set_text(s_prov_pass, s_prov_pass_buf);
        lv_scr_load(s_scr_prov);
    } else {
        render_level();
        sheet_render();
        lv_scr_load(s_scr);
    }
    ui_offset_reapply(app_cfg_get()->ui_dx, app_cfg_get()->ui_dy);
    lv_timer_create(tick_cb, 30, NULL);
    ESP_LOGI(TAG, "dial UI ready");
}

void ui_dial_refresh(void)
{
    s_sheet = 0;
    s_level = 1;
    if (net_mgr_get_mode() == NET_MODE_AP) {
        lv_scr_load(s_scr_prov);
        s_prov_shown = true;
    } else {
        lv_scr_load(s_scr);
        s_prov_shown = false;
        render_level();
        sheet_render();
    }
}

void ui_dial_scene_done(int scene_idx)
{
    const scene_def_t *sc = scene_get(scene_idx);
    if (!sc) {
        return;
    }
    snprintf(s_scene_toast, sizeof(s_scene_toast), "%s 已执行", sc->name);
    toast_show(s_scene_toast, 0);
}

void ui_dial_toast(const char *msg, int tone)
{
    toast_show(msg, tone);
}

void ui_offset_reapply(int32_t dx, int32_t dy)
{
    if (s_root) {
        lv_obj_set_pos(s_root, (lv_coord_t)dx, (lv_coord_t)dy);
    }
    if (s_root_prov) {
        lv_obj_set_pos(s_root_prov, (lv_coord_t)dx, (lv_coord_t)dy);
    }
}

void ui_dial_req_offset(int32_t dx, int32_t dy)
{
    s_off_req_dx = dx;
    s_off_req_dy = dy;
    s_off_req_flag = 1;
}
