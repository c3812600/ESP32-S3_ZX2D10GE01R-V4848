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
} app_cfg_t;

// Load config from NVS (falls back to build-time defaults). Call once at boot.
void app_cfg_init(void);

// Pointer to the live config (DRAM resident).
const app_cfg_t *app_cfg_get(void);

// Persist + apply new values (safe from any task).
void app_cfg_set_wifi(const char *ssid, const char *pass);
void app_cfg_set_mqtt(const char *host, int32_t port);

#ifdef __cplusplus
}
#endif
