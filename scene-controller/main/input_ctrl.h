#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    INPUT_EVT_ROTATE = 0,   // value = +n / -n scenes
    INPUT_EVT_CLICK,        // short press
    INPUT_EVT_LONG_CLICK,   // long press
} input_evt_type_t;

typedef struct {
    input_evt_type_t type;
    int32_t value;
} input_evt_t;

// Starts encoder + button polling task and event queue.
void input_ctrl_start(void);

// Non-blocking; returns false when no pending event. Called from the UI timer.
bool input_ctrl_poll(input_evt_t *out);

#ifdef __cplusplus
}
#endif
