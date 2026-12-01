#pragma once

#include "sdkconfig.h"

// ---- WiFi (auto-connect at boot; editable on-device) ----
#define APP_WIFI_SSID           CONFIG_APP_WIFI_SSID
#define APP_WIFI_PASS           CONFIG_APP_WIFI_PASS

// ---- MQTT (LAN broker; editable on-device) ----
#define APP_MQTT_HOST           CONFIG_APP_MQTT_HOST
#define APP_MQTT_PORT           CONFIG_APP_MQTT_PORT
#define APP_MQTT_USER           CONFIG_APP_MQTT_USER
#define APP_MQTT_PASS           CONFIG_APP_MQTT_PASS
#define APP_MQTT_TOPIC_PREFIX   CONFIG_APP_MQTT_TOPIC_PREFIX

// ---- Encoder ----
// One knob detent equals this many counts from encoder_ab.
// If turning one detent moves TWO scenes, raise this to 2.
#define APP_ENCODER_DIV         1

// ---- LED ring (WS2812 x13 on GPIO4) ----
#define APP_LED_GPIO            4
#define APP_LED_NUM             13
#define APP_LED_RMT_CHANNEL     1

// ---- Haptic motor on GPIO7 ----
#define APP_MOTOR_GPIO          7
#define APP_MOTOR_PULSE_MS      80

#define APP_FW_VERSION          "1.0.0"
