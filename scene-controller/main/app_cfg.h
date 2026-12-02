#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char wifi_ssid[33];
    char wifi_pass[65];
    char mqtt_host[64];
    int32_t mqtt_port;
    char mqtt_user[32];   // empty = anonymous MQTT
    char mqtt_pass[64];
    char web_pass[8];   // 6-digit web portal password, generated once
    int32_t ui_dx;      // screen alignment compensation (px)
    int32_t ui_dy;
} app_cfg_t;

// Load config from NVS (falls back to build-time defaults). Call once at boot.
void app_cfg_init(void);

// Pointer to the live config (DRAM resident).
const app_cfg_t *app_cfg_get(void);

// Persist + apply new values (safe from any task).
// app_cfg_set_mqtt: NULL host / port 0 / NULL user / NULL pass keep current.
//   user == "" clears MQTT auth entirely; non-empty user updates it
//   (pass only updated when non-empty).
void app_cfg_set_wifi(const char *ssid, const char *pass);
void app_cfg_set_mqtt(const char *host, int32_t port, const char *user, const char *pass);
void app_cfg_set_ui_offset(int32_t dx, int32_t dy);

#ifdef __cplusplus
}
#endif
