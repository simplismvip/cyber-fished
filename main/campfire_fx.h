#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CF_W 240
#define CF_H 240

typedef struct {
    uint8_t heat;
    uint8_t base_w;
    uint8_t cool;
    uint8_t lat;
    uint8_t breath;
    uint8_t wind;
    uint8_t sparks;
    uint8_t theme;
    uint8_t logs;
    uint8_t stars;
    uint8_t dither;
} cf_cfg_t;

void cf_default_cfg(cf_cfg_t* cfg);
/* 按火根的颜色转动调色板。和默认火色同色相时仍用原来的表。 */
void cf_set_color(uint8_t r, uint8_t g, uint8_t b);
/* 热场在进入场景时申请，离开时释放，避免常驻挤占 Wi-Fi 堆。 */
int cf_acquire(void);
void cf_release(void);
void cf_step(uint32_t t, const cf_cfg_t* cfg);
void cf_render(uint32_t t, const cf_cfg_t* cfg, uint16_t* dst);

#ifdef __cplusplus
}
#endif
