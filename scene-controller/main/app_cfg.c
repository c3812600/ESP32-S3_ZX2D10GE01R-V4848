#include "app_cfg.h"

#include <string.h>
#include <stdio.h>
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"
#include "esp_random.h"

#include "app_config.h"

static const char *TAG = "cfg";

// NOTE: on this board the PSRAM-backed .rodata read path is unreliable for some
// string literals, so every runtime string lives in internal DRAM (.data/.bss).
static char def_ssid[33] = APP_WIFI_SSID;
static char def_pass[65] = APP_WIFI_PASS;
static char def_host[64] = APP_MQTT_HOST;
static char def_mquser[32] = APP_MQTT_USER;
static char def_mqpass[64] = APP_MQTT_PASS;

static app_cfg_t s_cfg;

static void load_str(nvs_handle_t h, const char *key, char *dst, size_t dst_len)
{
    size_t len = dst_len;
    if (nvs_get_str(h, key, dst, &len) != ESP_OK) {
        // keep whatever default is already in dst
    }
}

void app_cfg_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    memset(&s_cfg, 0, sizeof(s_cfg));
    memcpy(s_cfg.wifi_ssid, def_ssid, sizeof(s_cfg.wifi_ssid));
    memcpy(s_cfg.wifi_pass, def_pass, sizeof(s_cfg.wifi_pass));
    memcpy(s_cfg.mqtt_host, def_host, sizeof(s_cfg.mqtt_host));
    memcpy(s_cfg.mqtt_user, def_mquser, sizeof(s_cfg.mqtt_user));
    memcpy(s_cfg.mqtt_pass, def_mqpass, sizeof(s_cfg.mqtt_pass));
    s_cfg.wifi_ssid[sizeof(s_cfg.wifi_ssid) - 1] = 0;
    s_cfg.wifi_pass[sizeof(s_cfg.wifi_pass) - 1] = 0;
    s_cfg.mqtt_host[sizeof(s_cfg.mqtt_host) - 1] = 0;
    s_cfg.mqtt_user[sizeof(s_cfg.mqtt_user) - 1] = 0;
    s_cfg.mqtt_pass[sizeof(s_cfg.mqtt_pass) - 1] = 0;
    s_cfg.mqtt_port = APP_MQTT_PORT;

    nvs_handle_t h;
    if (nvs_open("cfg", NVS_READONLY, &h) == ESP_OK) {
        load_str(h, "wifi_ssid", s_cfg.wifi_ssid, sizeof(s_cfg.wifi_ssid));
        load_str(h, "wifi_pass", s_cfg.wifi_pass, sizeof(s_cfg.wifi_pass));
        load_str(h, "mqtt_host", s_cfg.mqtt_host, sizeof(s_cfg.mqtt_host));
        load_str(h, "mqtt_user", s_cfg.mqtt_user, sizeof(s_cfg.mqtt_user));
        load_str(h, "mqtt_pass", s_cfg.mqtt_pass, sizeof(s_cfg.mqtt_pass));
        nvs_get_i32(h, "mqtt_port", &s_cfg.mqtt_port);
        load_str(h, "web_pass", s_cfg.web_pass, sizeof(s_cfg.web_pass));
        nvs_get_i32(h, "ui_dx", &s_cfg.ui_dx);
        nvs_get_i32(h, "ui_dy", &s_cfg.ui_dy);
        nvs_close(h);
    }
    if (s_cfg.mqtt_port <= 0 || s_cfg.mqtt_port > 65535) {
        s_cfg.mqtt_port = APP_MQTT_PORT;
    }
    if (s_cfg.web_pass[0] == 0) {
        snprintf(s_cfg.web_pass, sizeof(s_cfg.web_pass), "%06u",
                 (unsigned)(esp_random() % 900000u + 100000u));
        nvs_handle_t h2;
        if (nvs_open("cfg", NVS_READWRITE, &h2) == ESP_OK) {
            nvs_set_str(h2, "web_pass", s_cfg.web_pass);
            nvs_commit(h2);
            nvs_close(h2);
        }
    }
    ESP_LOGI(TAG, "cfg ready: ssid=%s mqtt=%s:%d web_pass=%s ui=(%d,%d)",
             s_cfg.wifi_ssid, s_cfg.mqtt_host, (int)s_cfg.mqtt_port, s_cfg.web_pass,
             (int)s_cfg.ui_dx, (int)s_cfg.ui_dy);
}

const app_cfg_t *app_cfg_get(void)
{
    return &s_cfg;
}

void app_cfg_set_wifi(const char *ssid, const char *pass)
{
    if (ssid) {
        strncpy(s_cfg.wifi_ssid, ssid, sizeof(s_cfg.wifi_ssid) - 1);
        s_cfg.wifi_ssid[sizeof(s_cfg.wifi_ssid) - 1] = 0;
    }
    if (pass) {
        strncpy(s_cfg.wifi_pass, pass, sizeof(s_cfg.wifi_pass) - 1);
        s_cfg.wifi_pass[sizeof(s_cfg.wifi_pass) - 1] = 0;
    }
    nvs_handle_t h;
    if (nvs_open("cfg", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, "wifi_ssid", s_cfg.wifi_ssid);
        nvs_set_str(h, "wifi_pass", s_cfg.wifi_pass);
        nvs_commit(h);
        nvs_close(h);
        ESP_LOGI(TAG, "wifi saved: ssid=%s", s_cfg.wifi_ssid);
    }
}

void app_cfg_set_mqtt(const char *host, int32_t port, const char *user, const char *pass)
{
    if (host && host[0]) {
        // keep only plausible host characters (guards against stray input)
        size_t n = 0;
        for (const char *p = host; *p && n < sizeof(s_cfg.mqtt_host) - 1; p++) {
            char c = *p;
            if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                c == '.' || c == '-' || c == '_' || c == ':') {
                s_cfg.mqtt_host[n++] = c;
            }
        }
        s_cfg.mqtt_host[n] = 0;
    }
    if (port > 0 && port <= 65535) {
        s_cfg.mqtt_port = port;
    }
    if (user && user[0]) {
        strncpy(s_cfg.mqtt_user, user, sizeof(s_cfg.mqtt_user) - 1);
        s_cfg.mqtt_user[sizeof(s_cfg.mqtt_user) - 1] = 0;
        if (pass && pass[0]) {
            strncpy(s_cfg.mqtt_pass, pass, sizeof(s_cfg.mqtt_pass) - 1);
            s_cfg.mqtt_pass[sizeof(s_cfg.mqtt_pass) - 1] = 0;
        }
    } else if (user) {
        // explicitly empty user -> drop MQTT auth entirely
        s_cfg.mqtt_user[0] = 0;
        s_cfg.mqtt_pass[0] = 0;
    }
    nvs_handle_t h;
    if (nvs_open("cfg", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, "mqtt_host", s_cfg.mqtt_host);
        nvs_set_i32(h, "mqtt_port", s_cfg.mqtt_port);
        nvs_set_str(h, "mqtt_user", s_cfg.mqtt_user);
        nvs_set_str(h, "mqtt_pass", s_cfg.mqtt_pass);
        nvs_commit(h);
        nvs_close(h);
        ESP_LOGI(TAG, "mqtt saved: %s@%s:%d", s_cfg.mqtt_user, s_cfg.mqtt_host, (int)s_cfg.mqtt_port);
    }
}

void app_cfg_set_ui_offset(int32_t dx, int32_t dy)
{
    s_cfg.ui_dx = dx;
    s_cfg.ui_dy = dy;
    nvs_handle_t h;
    if (nvs_open("cfg", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_i32(h, "ui_dx", dx);
        nvs_set_i32(h, "ui_dy", dy);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI(TAG, "ui offset saved: (%d,%d)", (int)dx, (int)dy);
}
