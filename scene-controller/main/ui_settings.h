#pragma once

#include <stdbool.h>
#include "input_ctrl.h"

#ifdef __cplusplus
extern "C" {
#endif

// On-device settings (WiFi / MQTT / status), driven by the knob.
// Renders into its own LVGL screen; exits back to the main scene page.

bool ui_settings_active(void);
void ui_settings_open_page(int page);          // 0 web info, 1 status, 2 calibration
void ui_settings_input(const input_evt_t *evt); // rotate / click / long click
void ui_settings_tick(void);                   // called from the UI timer

#ifdef __cplusplus
}
#endif
