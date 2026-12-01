#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// LAN web config portal (http://<device-ip>/).
// Lets a phone/PC browser edit WiFi + MQTT settings and test scenes.
void web_cfg_start(void);

#ifdef __cplusplus
}
#endif
