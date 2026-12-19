#include "blit.hpp"

#include "assets.hpp"
#include "display.hpp"

#include <cmath>

namespace {

int16_t s_sin[256];

int ClipShift(int v, int limit) {
    if (v > limit) {
        return limit;
    }
    if (v < -limit) {
        return -limit;
    }
    return v;
}

uint16_t Blend(uint16_t dst, uint16_t src, int alpha) {
    if (alpha >= 248) {
        return src;
    }
    const int w = (alpha + 4) >> 3;  // 0..32
    const int inv = 32 - w;
    const int dr = (dst >> 11) & 31;
    const int dg = (dst >> 5) & 63;
    const int db = dst & 31;
    const int sr = (src >> 11) & 31;
    const int sg = (src >> 5) & 63;
    const int sb = src & 31;
    const int r = (sr * w + dr * inv) >> 5;
    const int g = (sg * w + dg * inv) >> 5;
    const int b = (sb * w + db * inv) >> 5;
    return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

Rect MakeRect(int x, int y, int w, int h) {
    Rect r;
    r.x = x;
    r.y = y;
    r.w = w;
    r.h = h;
    r.valid = w > 0 && h > 0;
    return r;
}

}  // namespace

void blit_init() {
    for (int i = 0; i < 256; ++i) {
        const float a = static_cast<float>(i) * 6.2831853f / 256.0f;
        s_sin[i] = static_cast<int16_t>(sinf(a) * 32767.0f);
    }
}

Rect blit_fish(const Sprite* sprite, int dx, int dy, bool flip, int phase, int tail_amp, int squash_q8,
               int pitch, int scale_q8) {
    if (sprite == nullptr || sprite->rgb == nullptr || squash_q8 < 64 || scale_q8 < 64) {
        return {};
    }
    int dw = sprite->w * scale_q8 / 256;
    dw = (dw * squash_q8) >> 8;
    if (dw < 1) {
        dw = 1;
    }
    int dh = sprite->h * scale_q8 / 256;
    if (dh < 1) {
        dh = 1;
    }
    const int half = dw > 1 ? dw / 2 : 1;
    uint16_t* fb = display_fb();
    int min_shift = 0;
    int max_shift = 0;

    for (int x = 0; x < dw; ++x) {
        int sx = x * sprite->w / dw;
        if (flip) {
            sx = sprite->w - 1 - sx;
        }
        int tail = sx - sprite->w * 2 / 3;
        if (tail < 0) {
            tail = 0;
        }
        int shift = 0;
        if (tail_amp > 0 && tail > 0) {
            const int ang = (phase + sx * 5) & 255;
            const int span = sprite->w / 3 > 0 ? sprite->w / 3 : 1;
            shift = (s_sin[ang] * tail_amp * tail) / (span * 32767);
        }
        const int side = flip ? -1 : 1;
        shift += ((half - x) * pitch * side) / half;
        shift = ClipShift(shift, tail_amp + 3);
        if (shift < min_shift) {
            min_shift = shift;
        }
        if (shift > max_shift) {
            max_shift = shift;
        }
        const int x_out = dx + x;
        if ((unsigned)x_out >= kScreenW) {
            continue;
        }
        for (int y = 0; y < dh; ++y) {
            const int sy = y * sprite->h / dh;
            const int si = sy * sprite->w + sx;
            const int a = sprite->alpha[si];
            if (a < 8) {
                continue;
            }
            const int y_out = dy + y + shift;
            if ((unsigned)y_out >= kScreenH) {
                continue;
            }
            uint16_t& dst = fb[y_out * kScreenW + x_out];
            dst = Blend(dst, sprite->rgb[si], a);
        }
    }

    const int pad = tail_amp + 4;
    Rect r = MakeRect(dx, dy + min_shift - 1, dw, dh + (max_shift - min_shift) + 2);
    if (r.y > dy - pad) {
        r.h += r.y - (dy - pad);
        r.y = dy - pad;
    }
    display_dirty_add(r.y, r.h);
    return r;
}

Rect blit_shear(const Sprite* sprite, int dx, int dy, int phase, int amp) {
    if (sprite == nullptr || sprite->rgb == nullptr) {
        return {};
    }
    uint16_t* fb = display_fb();
    const int h = sprite->h;
    const int denom = h > 1 ? h - 1 : 1;
    for (int y = 0; y < h; ++y) {
        // 底部是根，几乎不动；越往叶尖弯得越多，叶尖比根稍晚一点。
        const int from_root = denom - y;
        const int bend = (from_root * from_root * 256) / (denom * denom);
        const int ang = (phase - (from_root * 36) / denom) & 255;
        const int shift = (static_cast<int>(s_sin[ang]) * amp * bend) / (256 * 32767);
        const int yy = dy + y;
        if ((unsigned)yy >= kScreenH) {
            continue;
        }
        for (int x = 0; x < sprite->w; ++x) {
            const int si = y * sprite->w + x;
            const int a = sprite->alpha[si];
            if (a < 8) {
                continue;
            }
            const int xx = dx + x + shift;
            if ((unsigned)xx >= kScreenW) {
                continue;
            }
            uint16_t& dst = fb[yy * kScreenW + xx];
            dst = Blend(dst, sprite->rgb[si], a);
        }
    }
    Rect r = MakeRect(dx - amp - 1, dy, sprite->w + amp * 2 + 2, h);
    display_dirty_add(r.y, r.h);
    return r;
}

static int Isqrt(int n) {
    if (n <= 0) {
        return 0;
    }
    int x = n;
    int y = (x + 1) / 2;
    while (y < x) {
        x = y;
        y = (x + n / x) / 2;
    }
    return x;
}

Rect blit_tilt(const Sprite* sprite, int dx, int dy, int lean_q8, int scale) {
    if (sprite == nullptr || sprite->rgb == nullptr) {
        return {};
    }
    if (scale < 1) {
        scale = 1;
    }
    const int sw = sprite->w;
    const int sh = sprite->h;
    const int vw = sw * scale;
    const int vh = sh * scale;
    const int hyp = Isqrt(256 * 256 + lean_q8 * lean_q8);
    const int cos_q15 = hyp > 0 ? (256 * 32768) / hyp : 32768;
    const int sin_q15 = hyp > 0 ? (lean_q8 * 32768) / hyp : 0;
    const int abs_c = cos_q15 < 0 ? -cos_q15 : cos_q15;
    const int abs_s = sin_q15 < 0 ? -sin_q15 : sin_q15;
    const int out_w = ((vw * abs_c + vh * abs_s) >> 15) + 2;
    const int out_h = ((vw * abs_s + vh * abs_c) >> 15) + 2;
    const int cx = dx + vw / 2;
    const int cy = dy + vh / 2;
    const int ox = cx - out_w / 2;
    const int oy = cy - out_h / 2;
    const int src_cx = sw / 2;
    const int src_cy = sh / 2;
    uint16_t* fb = display_fb();
    for (int y = 0; y < out_h; ++y) {
        const int yy = oy + y;
        if ((unsigned)yy >= kScreenH) {
            continue;
        }
        const int ry = yy - cy;
        for (int x = 0; x < out_w; ++x) {
            const int xx = ox + x;
            if ((unsigned)xx >= kScreenW) {
                continue;
            }
            const int rx = xx - cx;
            const int sx = src_cx + (((rx * cos_q15 + ry * sin_q15) >> 15) / scale);
            const int sy = src_cy + (((-rx * sin_q15 + ry * cos_q15) >> 15) / scale);
            if ((unsigned)sx >= static_cast<unsigned>(sw) || (unsigned)sy >= static_cast<unsigned>(sh)) {
                continue;
            }
            const int si = sy * sw + sx;
            const int a = sprite->alpha[si];
            if (a < 8) {
                continue;
            }
            uint16_t& dst = fb[yy * kScreenW + xx];
            dst = Blend(dst, sprite->rgb[si], a);
        }
    }
    Rect r = MakeRect(ox, oy, out_w, out_h);
    display_dirty_add(r.y, r.h);
    return r;
}

Rect blit_image(const Sprite* sprite, int dx, int dy) {
    if (sprite == nullptr || sprite->rgb == nullptr) {
        return {};
    }
    uint16_t* fb = display_fb();
    for (int y = 0; y < sprite->h; ++y) {
        const int yy = dy + y;
        if ((unsigned)yy >= kScreenH) {
            continue;
        }
        for (int x = 0; x < sprite->w; ++x) {
            const int xx = dx + x;
            if ((unsigned)xx >= kScreenW) {
                continue;
            }
            const int si = y * sprite->w + x;
            const int a = sprite->alpha[si];
            if (a < 8) {
                continue;
            }
            uint16_t& dst = fb[yy * kScreenW + xx];
            dst = Blend(dst, sprite->rgb[si], a);
        }
    }
    Rect r = MakeRect(dx, dy, sprite->w, sprite->h);
    display_dirty_add(r.y, r.h);
    return r;
}

void fill_ellipse(int cx, int cy, int rx, int ry, uint16_t color, int alpha) {
    if (rx <= 0 || ry <= 0 || alpha <= 0) {
        return;
    }
    uint16_t* fb = display_fb();
    const int rr = rx * rx * ry * ry;
    for (int y = -ry; y <= ry; ++y) {
        const int yy = cy + y;
        if ((unsigned)yy >= kScreenH) {
            continue;
        }
        for (int x = -rx; x <= rx; ++x) {
            if (x * x * ry * ry + y * y * rx * rx > rr) {
                continue;
            }
            const int xx = cx + x;
            if ((unsigned)xx >= kScreenW) {
                continue;
            }
            uint16_t& dst = fb[yy * kScreenW + xx];
            dst = Blend(dst, color, alpha);
        }
    }
    display_dirty_add(cy - ry, ry * 2 + 1);
}
