#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Dial UI: 3-level home hub (categories -> devices -> controls),
// quick panel (scenes + settings), connection status.
// Entry point for gui_user_init(); all LVGL work happens on the GUI task.

void ui_dial_init(void);

// Return to the dial home level (from settings sub-pages).
void ui_dial_refresh(void);

// Thread-safe: "XX 已执行" toast after a scene trigger (local or MQTT).
void ui_dial_scene_done(int scene_idx);

// Thread-safe generic toast. tone: 0 cyan, 1 amber, 2 coral
void ui_dial_toast(const char *msg, int tone);

// Screen alignment compensation (panel vs round bezel).
// Absolute: repositions the content roots to (dx, dy). LVGL-thread only.
void ui_offset_reapply(int32_t dx, int32_t dy);
// Thread-safe request variant (e.g. from the web server task).
void ui_dial_req_offset(int32_t dx, int32_t dy);

#ifdef __cplusplus
}
#endif
