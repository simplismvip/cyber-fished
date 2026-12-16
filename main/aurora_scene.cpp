#include "aurora_scene.hpp"

#include "fx.hpp"

#include <esp_log.h>
#include <esp_timer.h>

#include <cstring>

namespace {

struct Curtain {
    uint8_t phase;
    uint8_t freq;
    uint8_t core;
    uint8_t hot_r;
    uint8_t hot_g;
    uint8_t hot_b;
    uint8_t dim_r;
    uint8_t dim_g;
    uint8_t dim_b;
};

// core 是亮带在整屏高度上的位置，三道错开，铺满 240 行。
constexpr Curtain kCurtains[] = {
    {0, 2, 64, 40, 255, 150, 20, 80, 40},
    {80, 3, 120, 180, 80, 255, 40, 10, 70},
    {160, 5, 188, 80, 220, 255, 10, 40, 60},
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

struct Column {
    int top;
    int thick;
    int factor;
    int core;
    const Curtain* curtain;
};

void Prepare(Column& col, const Curtain& curtain, int x, int tick) {
    const int sway = Sin256(x * curtain.freq + tick + curtain.phase);
    col.top = sway / 5;
    col.thick = kScreenH - col.top;
    if (col.thick < 1) {
        col.thick = 1;
    }
    col.factor = 115 + (Sin256(x * 4 - tick * 2 + curtain.phase) + 127) / 2;
    const int wave = Sin256(x * 2 + curtain.phase + tick / 2) / 6;
    col.core = curtain.core + wave;
    col.curtain = &curtain;
}

void DrawSheets(int tick) {
    for (int x = 0; x < kScreenW; ++x) {
        Column cols[3];
        for (int i = 0; i < 3; ++i) {
            Prepare(cols[i], kCurtains[i], x, tick);
        }
        for (int y = 0; y < kScreenH; ++y) {
            int r = 0;
            int g = 0;
            int b = 0;
            for (const Column& col : cols) {
                const int u = (y - col.top) * 256 / col.thick;
                int delta = u - col.core;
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
                const int k = edge * col.factor / 256;
                if (k < 8) {
                    continue;
                }
                r += Channel(col.curtain->dim_r, col.curtain->hot_r, k);
                g += Channel(col.curtain->dim_g, col.curtain->hot_g, k);
                b += Channel(col.curtain->dim_b, col.curtain->hot_b, k);
            }
            if (r > 255) {
                r = 255;
            }
            if (g > 255) {
                g = 255;
            }
            if (b > 255) {
                b = 255;
            }
            if (r == 0 && g == 0 && b == 0) {
                continue;
            }
            AddPlot(x, y, Rgb565(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b)));
        }
    }
}

}  // namespace

void aurora_frame(float dt_sec) {
    (void)dt_sec;
    const int64_t t0 = esp_timer_get_time();
    std::memset(display_fb(), 0, kScreenW * kScreenH * sizeof(uint16_t));
    for (const auto& star : kStars) {
        DrawStar(star[0], star[1], s_tick);
    }
    DrawSheets(s_tick);
    s_tick = static_cast<uint8_t>(s_tick + 4);
    display_flush_full();
    static bool s_warned = false;
    const int64_t us = esp_timer_get_time() - t0;
    if (!s_warned && us > 45000) {
        s_warned = true;
        ESP_LOGW("aurora", "一帧 %lld us", static_cast<long long>(us));
    }
}
