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

// dx,dy 是左上角。squash_q8 = 256 表示原始宽度。pitch 让鱼头随上升下降轻微倾斜。
Rect blit_fish(const struct Sprite* sprite, int dx, int dy, bool flip, int phase, int tail_amp,
               int squash_q8, int pitch);

Rect blit_shear(const struct Sprite* sprite, int dx, int dy, int phase, int amp);

Rect blit_image(const struct Sprite* sprite, int dx, int dy);

void fill_ellipse(int cx, int cy, int rx, int ry, uint16_t color, int alpha);
