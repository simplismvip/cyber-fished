#include "aurora_scene.hpp"

#include "fx.hpp"

#include <cstring>

namespace {

constexpr int kHorizon = 156;

struct Curtain {
    uint8_t phase;
    uint8_t freq;
    uint8_t hot_r;
    uint8_t hot_g;
    uint8_t hot_b;
    uint8_t dim_r;
    uint8_t dim_g;
    uint8_t dim_b;
};

constexpr Curtain kCurtains[] = {
    {0, 2, 40, 255, 150, 20, 80, 40},
    {80, 3, 180, 80, 255, 40, 10, 70},
    {160, 5, 80, 220, 255, 10, 40, 60},
};

constexpr uint8_t kStars[][2] = {
    {18, 16},  {46, 28},  {78, 12},  {110, 22}, {150, 10}, {188, 18}, {222, 26},
    {28, 48},  {96, 40},  {168, 36}, {206, 52}, {12, 70},  {64, 64},  {132, 58},
    {236, 74}, {40, 88},  {200, 84},
};

uint8_t s_tick = 0;

int Channel(int dim, int hot, int k) {
    const int mixed = dim + (hot - dim) * k / 256;
    int out = mixed * k / 256;
    if (out < 0) {
        out = 0;
    } else if (out > 255) {
        out = 255;
    }
    return out;
}

void DrawStar(int x, int y, int tick) {
    const int bri = 90 + (Sin256(tick * 3 + x * 5) + 127) * 140 / 254;
    if (bri > 150) {
        const uint16_t arm = Rgb565(static_cast<uint8_t>(bri / 3), static_cast<uint8_t>(bri / 3),
                                    static_cast<uint8_t>(bri / 2));
        Plot(x, y - 1, arm);
        Plot(x - 1, y, arm);
        Plot(x + 1, y, arm);
    }
    int hi = bri + 30;
    if (hi > 255) {
        hi = 255;
    }
    Plot(x, y, Rgb565(static_cast<uint8_t>(bri), static_cast<uint8_t>(bri), static_cast<uint8_t>(hi)));
}

void DrawCurtain(const Curtain& curtain, int tick) {
    for (int x = 0; x < kScreenW; ++x) {
        const int sway = Sin256(x * curtain.freq + tick + curtain.phase);
        const int top = 28 + sway / 3;
        const int thick = 78 + Sin256(x * 2 + curtain.phase + tick / 2) / 4;
        const int bright = (Sin256(x * 4 - tick * 2 + curtain.phase) + 127) / 2;
        if (thick <= 0) {
            continue;
        }
        const int y0 = top < 0 ? 0 : top;
        int y1 = top + thick;
        if (y1 > kScreenH - 36) {
            y1 = kScreenH - 36;
        }
        const int factor = 115 + bright;
        for (int y = y0; y < y1; ++y) {
            const int u = (y - top) * 256 / thick;
            int delta = u - 108;
            if (delta < 0) {
                delta = -delta;
            }
            int edge = 256 - delta * 21 / 10;
            if (edge <= 0) {
                continue;
            }
            if (edge > 256) {
                edge = 256;
            }
            const int k = edge * factor / 256;
            if (k < 8) {
                continue;
            }
            const int r = Channel(curtain.dim_r, curtain.hot_r, k);
            const int g = Channel(curtain.dim_g, curtain.hot_g, k);
            const int b = Channel(curtain.dim_b, curtain.hot_b, k);
            AddPlot(x, y, Rgb565(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b)));
            const int mirror = 214 - y;
            if (mirror >= kHorizon && mirror < kScreenH) {
                AddPlot(x, mirror,
                        Rgb565(static_cast<uint8_t>(r / 4), static_cast<uint8_t>(g / 4),
                               static_cast<uint8_t>(b / 4)));
            }
        }
    }
}

}  // namespace

void aurora_frame(float dt_sec) {
    (void)dt_sec;
    std::memset(display_fb(), 0, kScreenW * kScreenH * sizeof(uint16_t));
    for (const auto& star : kStars) {
        DrawStar(star[0], star[1], s_tick);
    }
    for (const Curtain& curtain : kCurtains) {
        DrawCurtain(curtain, s_tick);
    }
    const uint16_t shore = Rgb565(18, 28, 36);
    uint16_t* row = display_fb() + kHorizon * kScreenW;
    for (int x = 0; x < kScreenW; ++x) {
        row[x] = shore;
    }
    s_tick = static_cast<uint8_t>(s_tick + 4);
    display_flush_full();
}
