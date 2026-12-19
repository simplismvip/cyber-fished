#pragma once

#include <stdint.h>

struct Rect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    bool valid = false;
};

void blit_init();

// dx,dy 是左上角。scale_q8 = 256 表示原图大小。squash_q8 = 256 表示不压扁宽度。
// pitch 让鱼头随上升下降轻微倾斜。
Rect blit_fish(const struct Sprite* sprite, int dx, int dy, bool flip, int phase, int tail_amp,
               int squash_q8, int pitch, int scale_q8 = 256);

Rect blit_shear(const struct Sprite* sprite, int dx, int dy, int phase, int amp);

Rect blit_image(const struct Sprite* sprite, int dx, int dy);

// lean_q8：每上升 256 像素横向偏移多少。正数时伞顶朝右，和斜着上浮的方向一致。
// scale 为整数倍放大，1 是原图。
Rect blit_tilt(const struct Sprite* sprite, int dx, int dy, int lean_q8, int scale = 1);

void fill_ellipse(int cx, int cy, int rx, int ry, uint16_t color, int alpha);
