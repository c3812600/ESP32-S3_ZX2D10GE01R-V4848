#include "app_cfg.h"

#include <string.h>
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"

#include "app_config.h"

static const char *TAG = "cfg";

// NOTE: on this board the PSRAM-backed .rodata read path is unreliable for some
// string literals, so every runtime string lives in internal DRAM (.data/.bss).
static char def_ssid[33] = APP_WIFI_SSID;
static char def_pass[65] = APP_WIFI_PASS;
static char def_host[64] = APP_MQTT_HOST;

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
    s_cfg.wifi_ssid[sizeof(s_cfg.wifi_ssid) - 1] = 0;
    s_cfg.wifi_pass[sizeof(s_cfg.wifi_pass) - 1] = 0;
    s_cfg.mqtt_host[sizeof(s_cfg.mqtt_host) - 1] = 0;
    s_cfg.mqtt_port = APP_MQTT_PORT;

    nvs_handle_t h;
    if (nvs_open("cfg", NVS_READONLY, &h) == ESP_OK) {
        load_str(h, "wifi_ssid", s_cfg.wifi_ssid, sizeof(s_cfg.wifi_ssid));
        load_str(h, "wifi_pass", s_cfg.wifi_pass, sizeof(s_cfg.wifi_pass));
        load_str(h, "mqtt_host", s_cfg.mqtt_host, sizeof(s_cfg.mqtt_host));
        nvs_get_i32(h, "mqtt_port", &s_cfg.mqtt_port);
        nvs_close(h);
    }
    if (s_cfg.mqtt_port <= 0 || s_cfg.mqtt_port > 65535) {
        s_cfg.mqtt_port = APP_MQTT_PORT;
    }
    ESP_LOGI(TAG, "cfg ready: ssid=%s mqtt=%s:%d", s_cfg.wifi_ssid, s_cfg.mqtt_host, (int)s_cfg.mqtt_port);
}

const app_cfg_t *app_cfg_get(void)
{
    return &s_cfg;
}

void app_cfg_set_wifi(const char *ssid, const char *pass)
{
    if (ssid && ssid[0]) {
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

void app_cfg_set_mqtt(const char *host, int32_t port)
{
    if (host && host[0]) {
        strncpy(s_cfg.mqtt_host, host, sizeof(s_cfg.mqtt_host) - 1);
        s_cfg.mqtt_host[sizeof(s_cfg.mqtt_host) - 1] = 0;
    }
    if (port > 0 && port <= 65535) {
        s_cfg.mqtt_port = port;
    }
    nvs_handle_t h;
    if (nvs_open("cfg", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, "mqtt_host", s_cfg.mqtt_host);
        nvs_set_i32(h, "mqtt_port", s_cfg.mqtt_port);
        nvs_commit(h);
        nvs_close(h);
        ESP_LOGI(TAG, "mqtt saved: %s:%d", s_cfg.mqtt_host, (int)s_cfg.mqtt_port);
    }
}
