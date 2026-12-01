#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void led_fx_start(void);

// Scene theme color used for the idle ring glow (any task).
void led_fx_set_scene_color(uint8_t r, uint8_t g, uint8_t b);

// Short bright burst on trigger (any task).
void led_fx_burst(uint8_t r, uint8_t g, uint8_t b);

// Network status: drives the idle ring style (any task).
void led_fx_set_net(bool wifi_up, bool mqtt_up);

#ifdef __cplusplus
}
#endif
