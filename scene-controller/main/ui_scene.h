#pragma once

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

#ifdef __cplusplus
}
#endif
