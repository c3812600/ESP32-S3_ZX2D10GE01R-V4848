#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NET_CONN_DOWN = 0,
    NET_CONN_CONNECTING,
    NET_CONN_UP,
} net_conn_state_t;

typedef struct {
    net_conn_state_t wifi;
    net_conn_state_t mqtt;
    char ip[16];
    int8_t rssi;
} net_status_t;

typedef enum {
    NET_MODE_STA = 0,   // joined the LAN router
    NET_MODE_AP,        // own hotspot, waiting for provisioning
} net_mode_t;

// Starts WiFi. If no SSID is configured (or STA cannot connect), it falls
// back to the AP provisioning hotspot.
void net_mgr_start(void);

net_mode_t net_mgr_get_mode(void);
const char *net_mgr_ap_name(void);   // e.g. "SceneKnob-A1B2C3"

// Drop back to the AP provisioning hotspot (clears nothing by itself).
void net_mgr_enter_ap_mode(void);

void net_mgr_get_status(net_status_t *out);

// Publish current scene id to the set topic (QoS1) and retain it on the
// state topic. Safe from any task.
void net_mgr_publish_scene(const char *scene_id);

// Invoked in the MQTT event task when a scene command arrives.
void net_mgr_set_scene_cmd_cb(void (*cb)(const char *scene_id));

// Device control channel:
//   publish   home/device/<key>/<idx>/set     {"on":1,"val":50}
//   subscribe home/device/<key>/<idx>/state   {"on":1,"val":50}
void net_mgr_publish_dev(const char *key, int idx, bool on, int val);
void net_mgr_set_dev_state_cb(void (*cb)(const char *key, int idx, bool on, int val));

// Re-apply config after on-device edits (safe from any task).
void net_mgr_apply_wifi(void);
void net_mgr_apply_mqtt(void);

#ifdef __cplusplus
}
#endif
