#include "count_scene.hpp"

#include "assets.hpp"
#include "display.hpp"

#include <cmath>
#include <cstdio>

namespace {

constexpr int kBarX = 28;
constexpr int kBarY = 158;
constexpr int kBarW = 184;
constexpr int kBarH = 16;
constexpr float kFillSec = 10.0f;
constexpr float kPeriod = 11.0f;

float s_time = 0;

void Plot(int x, int y, uint16_t color) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    display_fb()[y * kScreenW + x] = color;
}

void FillRect(int x, int y, int w, int h, uint16_t color) {
    if (w <= 0 || h <= 0) {
        return;
    }
    for (int yy = y; yy < y + h; ++yy) {
        if (static_cast<unsigned>(yy) >= kScreenH) {
            continue;
        }
        uint16_t* row = display_fb() + yy * kScreenW;
        for (int xx = x; xx < x + w; ++xx) {
            if (static_cast<unsigned>(xx) < kScreenW) {
                row[xx] = color;
            }
        }
    }
}

void Disc(int cx, int cy, int r, uint16_t color) {
    for (int y = -r; y <= r; ++y) {
        for (int x = -r; x <= r; ++x) {
            if (x * x + y * y <= r * r) {
                Plot(cx + x, cy + y, color);
            }
        }
    }
}

}  // namespace

void count_frame(float dt_sec) {
    float step = dt_sec > 0.0f ? dt_sec : 0.05f;
    if (step > 0.1f) {
        step = 0.1f;
    }
    s_time += step;
    const float cycle = std::fmod(s_time, kPeriod);
    int left = 10 - static_cast<int>(cycle);
    if (left < 0) {
        left = 0;
    }
    float fill = cycle / kFillSec;
    if (fill > 1.0f) {
        fill = 1.0f;
    }
    const int fill_w = static_cast<int>(kBarW * fill);

    display_copy_bg(true);
    char text[16];
    std::snprintf(text, sizeof(text), "%d", left);
    const int tw = font_measure(text, 2);
    font_draw((kScreenW - tw) / 2, 48, text, 2, Rgb565(245, 248, 252));

    FillRect(kBarX, kBarY, kBarW, kBarH, Rgb565(32, 40, 62));
    FillRect(kBarX, kBarY, fill_w, kBarH, Rgb565(48, 176, 255));
    if (fill_w > 2) {
        FillRect(kBarX + fill_w - 3, kBarY, 3, kBarH, Rgb565(210, 244, 255));
    }

    const float travel = std::fmod(s_time * 70.0f, static_cast<float>(kBarW));
    for (int i = 0; i < 5; ++i) {
        const float pos = std::fmod(travel + i * (kBarW / 5.0f), static_cast<float>(kBarW));
        const int x = kBarX + static_cast<int>(pos);
        const bool on_fill = x < kBarX + fill_w;
        const uint16_t color = on_fill ? Rgb565(255, 252, 240) : Rgb565(90, 120, 160);
        Disc(x, kBarY + kBarH / 2, on_fill ? 3 : 2, color);
    }
    display_flush_full();
}
