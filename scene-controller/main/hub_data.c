#include "hub_data.h"

#include <string.h>
#include "esp_log.h"

#include "net_mgr.h"

static const char *TAG = "hub";

// Table lives in .data (DRAM) — initializer bytes are copied by the ROM
// loader at boot (reliable; PSRAM-backed .rodata reads are not).
static hub_cat_t s_cats[4] = {
    {
        .name = "灯光", .key = "light", .dev_num = 4,
        .devs = {
            { "吸顶灯", true,  50 },
            { "氛围灯", false, 50 },
            { "台灯",   true,  50 },
            { "灯带",   false, 50 },
        },
        .detail_key = "亮度",
    },
    {
        .name = "空调", .key = "climate", .dev_num = 4,
        .devs = {
            { "客厅空调", true,  50 },
            { "卧室空调", false, 50 },
            { "新风机",   true,  50 },
            { "地暖",     false, 50 },
        },
        .detail_key = "温度",
    },
    {
        .name = "窗帘", .key = "curtain", .dev_num = 4,
        .devs = {
            { "客厅窗帘", true,  50 },
            { "卧室窗帘", true,  50 },
            { "纱帘",     false, 50 },
            { "百叶窗",   false, 50 },
        },
        .detail_key = "开合",
    },
    {
        .name = "离家", .key = "", .dev_num = 0,
    },
};

bool hub_cat_is_scene(int cat)
{
    return cat == 3;
}

int hub_cat_num(void)
{
    return 4;
}

const hub_cat_t *hub_cat(int i)
{
    if (i < 0 || i > 3) {
        return NULL;
    }
    return &s_cats[i];
}

void hub_set_dev_on(int cat, int dev, bool on)
{
    if (cat < 0 || cat > 2 || dev < 0 || dev >= s_cats[cat].dev_num) {
        return;
    }
    s_cats[cat].devs[dev].on = on;
    net_mgr_publish_dev(s_cats[cat].key, dev, on, s_cats[cat].devs[dev].val);
}

void hub_set_dev_val(int cat, int dev, int16_t val)
{
    if (cat < 0 || cat > 2 || dev < 0 || dev >= s_cats[cat].dev_num) {
        return;
    }
    s_cats[cat].devs[dev].val = val;
    net_mgr_publish_dev(s_cats[cat].key, dev, s_cats[cat].devs[dev].on, val);
}

void hub_update_dev(int cat, int dev, bool on, int16_t val)
{
    if (cat < 0 || cat > 2 || dev < 0 || dev >= s_cats[cat].dev_num) {
        return;
    }
    s_cats[cat].devs[dev].on = on;
    s_cats[cat].devs[dev].val = val;
    ESP_LOGI(TAG, "state %s/%d on=%d val=%d", s_cats[cat].key, dev, (int)on, (int)val);
}

int hub_online_count(void)
{
    int n = 0;
    for (int c = 0; c < 3; c++) {
        for (int d = 0; d < s_cats[c].dev_num; d++) {
            if (s_cats[c].devs[d].on) {
                n++;
            }
        }
    }
    return n;
}
