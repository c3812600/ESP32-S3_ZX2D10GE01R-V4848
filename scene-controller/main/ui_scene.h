#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

// Build the UI. Called from gui_user_init() on the LVGL task.
void ui_scene_init(void);

// Direct refresh, LVGL thread only.
void ui_scene_show(int index);
void ui_scene_toast_executed(void);
void ui_scene_refresh(void);   // load main page and redraw current scene

// Thread-safe requests; applied by the internal UI timer.
void ui_scene_req_show(int index);
void ui_scene_req_toast(void);

// Screen alignment compensation (panel vs round bezel).
// Shift direct children of a freshly built screen by the current offset.
void ui_offset_shift_screen(lv_obj_t *scr);
// Move the already-shifted static screens to a new offset (delta).
void ui_offset_reapply(int32_t dx, int32_t dy);

#ifdef __cplusplus
}
#endif
