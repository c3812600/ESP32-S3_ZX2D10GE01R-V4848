#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *id;        // MQTT payload, e.g. "home"
    const char *name;      // display name, e.g. "回家"
    const char *subtitle;  // short hint under the name
    uint8_t r, g, b;       // theme color
} scene_def_t;

void scene_ctrl_init(void);

int scene_count(void);
const scene_def_t *scene_get(int index);
const scene_def_t *scene_current(void);

int scene_index(void);

// Update selected scene (model + LED color only, no UI call).
// Wraps around; caller refreshes the UI itself (UI thread) or the
// UI timer picks up the request later.
void scene_select(int index);

int scene_find(const char *id);          // -1 if unknown

// Execute a scene: publish MQTT, LED burst, haptic, request UI feedback.
// Safe to call from any task (e.g. MQTT event handler).
void scene_trigger(int index);
void scene_trigger_id(const char *id);

#ifdef __cplusplus
}
#endif
