#include "net_mgr.h"

#include <string.h>
#include <stdio.h>
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "lwip/ip4_addr.h"
#include "mqtt_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"

#include "app_config.h"
#include "app_cfg.h"
#include "led_fx.h"

static const char *TAG = "net";

#define WIFI_CONNECTED_BIT BIT0

// Runtime strings must live in DRAM on this board (see app_cfg.c note).
static char s_topic_prefix[32] = APP_MQTT_TOPIC_PREFIX;
static char s_topic_set[64];
static char s_topic_state[64];
static char s_topic_status[64];
static char s_client_id[32];
static char s_online[8] = "online";
static char s_offline[8] = "offline";
static char s_msg_scene[16];

static EventGroupHandle_t s_wifi_events;
static esp_mqtt_client_handle_t s_mqtt;
static esp_timer_handle_t s_reconnect_timer;
static esp_timer_handle_t s_ap_fallback_timer;
static void (*s_scene_cmd_cb)(const char *scene_id);
static void (*s_dev_state_cb)(const char *key, int idx, bool on, int val);
static char s_topic_dev[64];

static volatile net_mode_t s_mode = NET_MODE_STA;
static char s_ap_name[24];
static char s_ap_ip[16] = "192.168.4.1";

static volatile net_conn_state_t s_wifi_state = NET_CONN_DOWN;
static volatile net_conn_state_t s_mqtt_state = NET_CONN_DOWN;
static volatile int8_t s_rssi;
static char s_ip[16];

// echo suppression: the device both publishes to and subscribes on the set
// topic, so its own messages come back and must not re-trigger scenes.
static char s_last_pub_id[16];
static int64_t s_last_pub_us;

static void set_online_flag(bool online)
{
    if (!s_mqtt) {
        return;
    }
    esp_mqtt_client_publish(s_mqtt, s_topic_status, online ? s_online : s_offline, 0, 1, 1);
}

static void reconnect_timer_cb(void *arg)
{
    esp_wifi_connect();
}

static void ap_fallback_timer_cb(void *arg)
{
    // STA never came up: fall back to the provisioning hotspot
    if (s_mode == NET_MODE_STA && s_wifi_state != NET_CONN_UP) {
        net_mgr_enter_ap_mode();
    }
}


static void handle_dev_state(const char *topic, const char *payload)
{
    // topic: <prefix>/device/<key>/<idx>/state
    const char *p = strstr(topic, "/device/");
    if (!p || !s_dev_state_cb) {
        return;
    }
    p += 8;
    char key[12];
    int n = 0;
    while (*p && *p != '/' && n < (int)sizeof(key) - 1) {
        key[n++] = *p++;
    }
    key[n] = 0;
    if (*p != '/') {
        return;
    }
    int idx = atoi(p + 1);
    const char *on_s = strstr(payload, "\"on\":");
    const char *val_s = strstr(payload, "\"val\":");
    bool on = on_s ? (atoi(on_s + 5) != 0) : false;
    int val = val_s ? atoi(val_s + 5) : 0;
    s_dev_state_cb(key, idx, on, val);
}

static void mqtt_start(void);

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        s_wifi_state = NET_CONN_CONNECTING;
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_wifi_state = NET_CONN_CONNECTING;
        s_mqtt_state = NET_CONN_DOWN;
        xEventGroupClearBits(s_wifi_events, WIFI_CONNECTED_BIT);
        led_fx_set_net(false, false);
        esp_timer_start_once(s_reconnect_timer, 1000 * 1000ULL);
        if (s_mode == NET_MODE_STA) {
            esp_timer_start_once(s_ap_fallback_timer, 60 * 1000 * 1000ULL);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)data;
        esp_timer_stop(s_ap_fallback_timer);
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&event->ip_info.ip));
        s_wifi_state = NET_CONN_UP;
        wifi_ap_record_t ap;
        s_rssi = 0;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            s_rssi = ap.rssi;
        }
        xEventGroupSetBits(s_wifi_events, WIFI_CONNECTED_BIT);
        ESP_LOGI(TAG, "WiFi up, ip=%s rssi=%d", s_ip, (int)s_rssi);
        led_fx_set_net(true, false);
        mqtt_start();
    }
}

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
static void mqtt_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    esp_mqtt_event_handle_t event = data;
    switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED:
        s_mqtt_state = NET_CONN_UP;
        led_fx_set_net(true, true);
        set_online_flag(true);
        esp_mqtt_client_subscribe(s_mqtt, s_topic_set, 1);
        esp_mqtt_client_subscribe(s_mqtt, s_topic_dev, 1);
        ESP_LOGI(TAG, "MQTT connected");
        break;
    case MQTT_EVENT_DISCONNECTED:
        s_mqtt_state = NET_CONN_DOWN;
        led_fx_set_net(s_wifi_state == NET_CONN_UP, false);
        ESP_LOGW(TAG, "MQTT disconnected");
        break;
    case MQTT_EVENT_DATA: {
        char topic[48] = {0};
        char payload[16] = {0};
        int tlen = event->topic_len < (int)sizeof(topic) - 1 ? event->topic_len : (int)sizeof(topic) - 1;
        int dlen = event->data_len < (int)sizeof(payload) - 1 ? event->data_len : (int)sizeof(payload) - 1;
        memcpy(topic, event->topic, tlen);
        memcpy(payload, event->data, dlen);
        handle_dev_state(topic, payload);
        if (strcmp(topic, s_topic_set) == 0 && s_scene_cmd_cb) {
            bool own_echo = s_last_pub_id[0] && strcmp(payload, s_last_pub_id) == 0 &&
                            (esp_timer_get_time() - s_last_pub_us) < 3000000LL;
            if (own_echo) {
                ESP_LOGI(TAG, "ignore own echo: %s", payload);
            } else {
                s_scene_cmd_cb(payload);
            }
        }
        break;
    }
    default:
        break;
    }
}
#else
static void mqtt_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *data)
{
    esp_mqtt_event_handle_t event = data;
    switch (event->event_id) {
    case MQTT_EVENT_CONNECTED:
        s_mqtt_state = NET_CONN_UP;
        led_fx_set_net(true, true);
        set_online_flag(true);
        esp_mqtt_client_subscribe(s_mqtt, s_topic_set, 1);
        esp_mqtt_client_subscribe(s_mqtt, s_topic_dev, 1);
        ESP_LOGI(TAG, "MQTT connected");
        break;
    case MQTT_EVENT_DISCONNECTED:
        s_mqtt_state = NET_CONN_DOWN;
        led_fx_set_net(s_wifi_state == NET_CONN_UP, false);
        ESP_LOGW(TAG, "MQTT disconnected");
        break;
    case MQTT_EVENT_DATA: {
        char topic[48] = {0};
        char payload[16] = {0};
        int tlen = event->topic_len < (int)sizeof(topic) - 1 ? event->topic_len : (int)sizeof(topic) - 1;
        int dlen = event->data_len < (int)sizeof(payload) - 1 ? event->data_len : (int)sizeof(payload) - 1;
        memcpy(topic, event->topic, tlen);
        memcpy(payload, event->data, dlen);
        handle_dev_state(topic, payload);
        if (strcmp(topic, s_topic_set) == 0 && s_scene_cmd_cb) {
            bool own_echo = s_last_pub_id[0] && strcmp(payload, s_last_pub_id) == 0 &&
                            (esp_timer_get_time() - s_last_pub_us) < 3000000LL;
            if (own_echo) {
                ESP_LOGI(TAG, "ignore own echo: %s", payload);
            } else {
                s_scene_cmd_cb(payload);
            }
        }
        break;
    }
    default:
        break;
    }
}
#endif

static void mqtt_start(void)
{
    if (s_mqtt) {
        esp_mqtt_client_start(s_mqtt);
        return;
    }

    const app_cfg_t *c = app_cfg_get();

    esp_mqtt_client_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
    cfg.broker.address.hostname = c->mqtt_host;
    cfg.broker.address.port = (uint32_t)c->mqtt_port;
    cfg.broker.address.transport = MQTT_TRANSPORT_OVER_TCP;
    cfg.credentials.client_id = s_client_id;
    if (c->mqtt_user[0]) {
        cfg.credentials.username = c->mqtt_user;
        cfg.credentials.authentication.password = c->mqtt_pass;
    }
    cfg.session.last_will.topic = s_topic_status;
    cfg.session.last_will.msg = s_offline;
    cfg.session.last_will.qos = 1;
    cfg.session.last_will.retain = 1;
    cfg.network.reconnect_timeout_ms = 5000;
#else
    cfg.host = c->mqtt_host;
    cfg.port = (uint32_t)c->mqtt_port;
    cfg.transport = MQTT_TRANSPORT_OVER_TCP;
    cfg.client_id = s_client_id;
    if (c->mqtt_user[0]) {
        cfg.username = c->mqtt_user;
        cfg.password = c->mqtt_pass;
    }
    cfg.lwt_topic = s_topic_status;
    cfg.lwt_msg = s_offline;
    cfg.lwt_qos = 1;
    cfg.lwt_retain = 1;
    cfg.reconnect_timeout_ms = 5000;
#endif

    s_mqtt = esp_mqtt_client_init(&cfg);
    if (!s_mqtt) {
        ESP_LOGE(TAG, "mqtt init failed");
        return;
    }
    esp_mqtt_client_register_event(s_mqtt, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    esp_mqtt_client_start(s_mqtt);
    ESP_LOGI(TAG, "mqtt starting, broker=%s:%d", c->mqtt_host, (int)c->mqtt_port);
}

void net_mgr_enter_ap_mode(void)
{
    ESP_LOGW(TAG, "entering AP provisioning mode (%s)", s_ap_name);
    s_mode = NET_MODE_AP;
    s_wifi_state = NET_CONN_UP;
    s_mqtt_state = NET_CONN_DOWN;
    strncpy(s_ip, s_ap_ip, sizeof(s_ip));
    s_ip[sizeof(s_ip) - 1] = 0;

    esp_timer_stop(s_reconnect_timer);
    esp_timer_stop(s_ap_fallback_timer);

    wifi_config_t ap_cfg;
    memset(&ap_cfg, 0, sizeof(ap_cfg));
    strncpy((char *)ap_cfg.ap.ssid, s_ap_name, sizeof(ap_cfg.ap.ssid) - 1);
    ap_cfg.ap.ssid_len = (uint8_t)strlen(s_ap_name);
    ap_cfg.ap.channel = 6;
    ap_cfg.ap.max_connection = 4;
    ap_cfg.ap.authmode = WIFI_AUTH_OPEN;

    esp_wifi_set_mode(WIFI_MODE_AP);
    esp_wifi_set_config(WIFI_IF_AP, &ap_cfg);
    led_fx_set_net(true, false);
}

net_mode_t net_mgr_get_mode(void)
{
    return s_mode;
}

const char *net_mgr_ap_name(void)
{
    return s_ap_name;
}

void net_mgr_start(void)
{
    snprintf(s_topic_set, sizeof(s_topic_set), "%s/scene/set", s_topic_prefix);
    snprintf(s_topic_state, sizeof(s_topic_state), "%s/controller/scene", s_topic_prefix);
    snprintf(s_topic_status, sizeof(s_topic_status), "%s/controller/status", s_topic_prefix);
    snprintf(s_topic_dev, sizeof(s_topic_dev), "%s/device/+/+/state", s_topic_prefix);

    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(s_client_id, sizeof(s_client_id), "knob-scene-%02x%02x%02x", mac[3], mac[4], mac[5]);
    snprintf(s_ap_name, sizeof(s_ap_name), "SceneKnob-%02X%02X%02X", mac[3], mac[4], mac[5]);

    s_wifi_events = xEventGroupCreate();

    const esp_timer_create_args_t targs = {
        .callback = reconnect_timer_cb,
        .name = "wifi_reconn",
    };
    esp_timer_create(&targs, &s_reconnect_timer);
    const esp_timer_create_args_t fargs = {
        .callback = ap_fallback_timer_cb,
        .name = "ap_fallback",
    };
    esp_timer_create(&fargs, &s_ap_fallback_timer);

    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&init_cfg);
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, NULL);

    if (app_cfg_get()->wifi_ssid[0] == 0) {
        // first boot: no credentials yet -> own hotspot for provisioning
        esp_wifi_set_mode(WIFI_MODE_AP);
        esp_wifi_start();
        net_mgr_enter_ap_mode();
        return;
    }

    s_mode = NET_MODE_STA;
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_start();
    net_mgr_apply_wifi();
    esp_timer_start_once(s_ap_fallback_timer, 60 * 1000 * 1000ULL);
    ESP_LOGI(TAG, "WiFi starting, ssid=%s", app_cfg_get()->wifi_ssid);
}

void net_mgr_get_status(net_status_t *out)
{
    out->wifi = s_wifi_state;
    out->mqtt = s_mqtt_state;
    out->rssi = s_rssi;
    strncpy(out->ip, s_ip, sizeof(out->ip));
    out->ip[sizeof(out->ip) - 1] = 0;
    if (s_mode == NET_MODE_STA && s_wifi_state == NET_CONN_UP) {
        wifi_ap_record_t ap;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            out->rssi = ap.rssi;
        }
    }
}

void net_mgr_publish_scene(const char *scene_id)
{
    if (!s_mqtt || s_mqtt_state != NET_CONN_UP) {
        ESP_LOGW(TAG, "publish skipped, mqtt down");
        return;
    }
    strncpy(s_msg_scene, scene_id, sizeof(s_msg_scene) - 1);
    s_msg_scene[sizeof(s_msg_scene) - 1] = 0;
    strncpy(s_last_pub_id, scene_id, sizeof(s_last_pub_id) - 1);
    s_last_pub_id[sizeof(s_last_pub_id) - 1] = 0;
    s_last_pub_us = esp_timer_get_time();
    esp_mqtt_client_publish(s_mqtt, s_topic_set, s_msg_scene, 0, 1, 0);
    esp_mqtt_client_publish(s_mqtt, s_topic_state, s_msg_scene, 0, 1, 1);
}

void net_mgr_set_scene_cmd_cb(void (*cb)(const char *scene_id))
{
    s_scene_cmd_cb = cb;
}

void net_mgr_apply_wifi(void)
{
    const app_cfg_t *c = app_cfg_get();
    if (c->wifi_ssid[0] == 0) {
        net_mgr_enter_ap_mode();
        return;
    }

    s_mode = NET_MODE_STA;
    wifi_config_t wc;
    memset(&wc, 0, sizeof(wc));
    memcpy(wc.sta.ssid, c->wifi_ssid, sizeof(wc.sta.ssid));
    memcpy(wc.sta.password, c->wifi_pass, sizeof(wc.sta.password));
    wc.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_disconnect();
    esp_wifi_set_config(WIFI_IF_STA, &wc);
    s_wifi_state = NET_CONN_CONNECTING;
    esp_wifi_connect();
    esp_timer_start_once(s_ap_fallback_timer, 60 * 1000 * 1000ULL);
    ESP_LOGI(TAG, "wifi apply: ssid=%s", c->wifi_ssid);
}

void net_mgr_apply_mqtt(void)
{
    if (s_mqtt) {
        esp_mqtt_client_destroy(s_mqtt);
        s_mqtt = NULL;
    }
    s_mqtt_state = NET_CONN_DOWN;
    if (s_wifi_state == NET_CONN_UP) {
        mqtt_start();
    }
}

void net_mgr_publish_dev(const char *key, int idx, bool on, int val)
{
    if (!s_mqtt || s_mqtt_state != NET_CONN_UP) {
        ESP_LOGW(TAG, "dev publish skipped, mqtt down");
        return;
    }
    char topic[64];
    char payload[40];
    snprintf(topic, sizeof(topic), "%s/device/%s/%d/set", s_topic_prefix, key, idx);
    snprintf(payload, sizeof(payload), "{\"on\":%d,\"val\":%d}", on ? 1 : 0, val);
    esp_mqtt_client_publish(s_mqtt, topic, payload, 0, 1, 0);
}

void net_mgr_set_dev_state_cb(void (*cb)(const char *key, int idx, bool on, int val))
{
    s_dev_state_cb = cb;
}
