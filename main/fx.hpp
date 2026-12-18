#pragma once

#include "display.hpp"

// 程序化场景共用的像素工具。查表正弦，避免在粒子循环里调用 libm。

constexpr int8_t kSin64[64] = {
    0,   12,  25,  37,  49,  60,  71,  81,  90,  98,  106, 112, 117, 122, 125, 126,
    127, 126, 125, 122, 117, 112, 106, 98,  90,  81,  71,  60,  49,  37,  25,  12,
    0,   -12, -25, -37, -49, -60, -71, -81, -90, -98, -106, -112, -117, -122, -125, -126,
    -127, -126, -125, -122, -117, -112, -106, -98, -90, -81, -71, -60, -49, -37, -25, -12,
};

inline int Sin256(int phase) {
    return kSin64[(static_cast<unsigned>(phase) >> 2) & 63];
}

inline int Cos256(int phase) {
    return Sin256(phase + 64);
}

struct Rng {
    uint32_t s;

    uint8_t U8() {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return static_cast<uint8_t>(s >> 16);
    }

    int Upto(int n) {
        if (n <= 1) {
            return 0;
        }
        return static_cast<int>(U8() % static_cast<unsigned>(n));
    }
};

inline void Plot(int x, int y, uint16_t color) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    display_fb()[y * kScreenW + x] = color;
}

inline uint16_t Blend565(uint16_t dst, uint16_t src, int a) {
    if (a >= 8) {
        return src;
    }
    if (a <= 0) {
        return dst;
    }
    const int dr = (dst >> 11) & 31;
    const int dg = (dst >> 5) & 63;
    const int db = dst & 31;
    const int sr = (src >> 11) & 31;
    const int sg = (src >> 5) & 63;
    const int sb = src & 31;
    const int r = dr + (((sr - dr) * a) >> 3);
    const int g = dg + (((sg - dg) * a) >> 3);
    const int b = db + (((sb - db) * a) >> 3);
    return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

inline void BlendPlot(int x, int y, uint16_t src, int a) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    uint16_t* p = display_fb() + y * kScreenW + x;
    *p = Blend565(*p, src, a);
}

inline int Isqrt(int n) {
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

inline void FillEll(int cx, int cy, int rx, int ry, uint16_t color, int blend) {
    if (rx <= 0 || ry <= 0) {
        if (blend > 0) {
            BlendPlot(cx, cy, color, blend);
        } else {
            Plot(cx, cy, color);
        }
        return;
    }
    if (cx + rx < 0 || cy + ry < 0 || cx - rx >= kScreenW || cy - ry >= kScreenH) {
        return;
    }
    uint16_t* fb = display_fb();
    const int ry2 = ry * ry;
    for (int dy = -ry; dy <= ry; ++dy) {
        const int y = cy + dy;
        if (static_cast<unsigned>(y) >= kScreenH) {
            continue;
        }
        const int inner = ry2 - dy * dy;
        const int span = rx * Isqrt(inner) / ry;
        int x0 = cx - span;
        int x1 = cx + span;
        if (x0 < 0) {
            x0 = 0;
        }
        if (x1 >= kScreenW) {
            x1 = kScreenW - 1;
        }
        uint16_t* row = fb + y * kScreenW;
        for (int x = x0; x <= x1; ++x) {
            if (blend > 0) {
                row[x] = Blend565(row[x], color, blend);
            } else {
                row[x] = color;
            }
        }
    }
}

inline void Circle(int cx, int cy, int r, uint16_t color) {
    if (r <= 0) {
        Plot(cx, cy, color);
        return;
    }
    int x = 0;
    int y = r;
    int d = 3 - 2 * r;
    while (y >= x) {
        Plot(cx + x, cy + y, color);
        Plot(cx - x, cy + y, color);
        Plot(cx + x, cy - y, color);
        Plot(cx - x, cy - y, color);
        Plot(cx + y, cy + x, color);
        Plot(cx - y, cy + x, color);
        Plot(cx + y, cy - x, color);
        Plot(cx - y, cy - x, color);
        ++x;
        if (d > 0) {
            --y;
            d += 4 * (x - y) + 10;
        } else {
            d += 4 * x + 6;
        }
    }
}

inline void FlatOval(int cx, int cy, int rx, int ry, uint16_t color) {
    if (rx < 1) {
        rx = 1;
    }
    if (ry < 1) {
        ry = 1;
    }
    const int rx2 = rx * rx;
    for (int dx = -rx; dx <= rx; ++dx) {
        const int dy = ry * Isqrt(rx2 - dx * dx) / rx;
        Plot(cx + dx, cy - dy, color);
        if (dy != 0) {
            Plot(cx + dx, cy + dy, color);
        }
    }
}

inline void AddPlot(int x, int y, uint16_t src) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    uint16_t* p = display_fb() + y * kScreenW + x;
    const uint16_t dst = *p;
    int r = ((dst >> 11) & 31) + ((src >> 11) & 31);
    int g = ((dst >> 5) & 63) + ((src >> 5) & 63);
    int b = (dst & 31) + (src & 31);
    if (r > 31) {
        r = 31;
    }
    if (g > 63) {
        g = 63;
    }
    if (b > 31) {
        b = 31;
    }
    *p = static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

inline uint16_t Dim565(uint16_t color, int num, int den) {
    if (den <= 0) {
        return 0;
    }
    const int r = ((color >> 11) & 31) * num / den;
    const int g = ((color >> 5) & 63) * num / den;
    const int b = (color & 31) * num / den;
    return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

inline void AddLine(int x0, int y0, int x1, int y1, uint16_t color, int width) {
    const int dx = x1 - x0;
    const int dy = y1 - y0;
    const int adx = dx < 0 ? -dx : dx;
    const int ady = dy < 0 ? -dy : dy;
    int len = adx > ady ? adx : ady;
    if (len < 1) {
        AddPlot(x0, y0, color);
        return;
    }
    if (len > 360) {
        len = 360;
    }
    const int sx = dx * 256 / len;
    const int sy = dy * 256 / len;
    int x = x0 << 8;
    int y = y0 << 8;
    if (width <= 0) {
        for (int i = 0; i <= len; ++i) {
            AddPlot(x >> 8, y >> 8, color);
            x += sx;
            y += sy;
        }
        return;
    }
    if (width > 6) {
        width = 6;
    }
    const int px = -dy * 256 / len;
    const int py = dx * 256 / len;
    uint16_t shade[13];
    for (int w = -width; w <= width; ++w) {
        int fall = 255 - (w < 0 ? -w : w) * 220 / (width + 1);
        if (fall < 20) {
            fall = 0;
        }
        shade[w + width] = Dim565(color, fall, 255);
    }
    for (int i = 0; i <= len; ++i) {
        const int bx = x >> 8;
        const int by = y >> 8;
        for (int w = -width; w <= width; ++w) {
            const uint16_t c = shade[w + width];
            if (c == 0) {
                continue;
            }
            AddPlot(bx + ((px * w) >> 8), by + ((py * w) >> 8), c);
        }
        x += sx;
        y += sy;
    }
}

inline void Line(int x0, int y0, int x1, int y1, uint16_t color) {
    const int dx = x0 < x1 ? x1 - x0 : x0 - x1;
    const int dy = y0 < y1 ? y0 - y1 : y1 - y0;
    const int sx = x0 < x1 ? 1 : -1;
    const int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (int n = 0; n < 512; ++n) {
        Plot(x0, y0, color);
        if (x0 == x1 && y0 == y1) {
            break;
        }
        const int e2 = err * 2;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}
