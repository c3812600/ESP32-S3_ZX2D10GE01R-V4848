#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Home-hub device model: 3 controllable categories + scene entry.
// MQTT device control:
//   publish   home/device/<key>/<idx>/set    {"on":1,"val":50}
//   subscribe home/device/<key>/<idx>/state {"on":1,"val":50} (retained)
//
// All strings are embedded char arrays (.data / DRAM) — pointer-to-literal
// is not safe on this board (PSRAM-backed .rodata reads are unreliable).

typedef struct {
    char name[24];
    bool on;
    int16_t val;      // brightness % / temperature / opening %
} hub_dev_t;

typedef struct {
    char name[8];        // category display name
    char key[12];        // mqtt key: light / climate / curtain ("" for scene entry)
    int dev_num;
    hub_dev_t devs[4];
    char detail_key[8];  // 亮度 / 温度 / 开合
} hub_cat_t;

bool hub_cat_is_scene(int cat);
int hub_cat_num(void);                 // 4 (3 devices + scene entry)
const hub_cat_t *hub_cat(int i);

void hub_set_dev_on(int cat, int dev, bool on);      // local + mqtt publish
void hub_set_dev_val(int cat, int dev, int16_t val); // local + mqtt publish
void hub_update_dev(int cat, int dev, bool on, int16_t val); // mqtt -> local

int hub_online_count(void);            // devices currently on

#ifdef __cplusplus
}
#endif
