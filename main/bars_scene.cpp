#include "bars_scene.hpp"

#include "display.hpp"

#include <cmath>

namespace {

constexpr int kCols = 16;
constexpr int kRows = 14;
constexpr int kCellW = 10;
constexpr int kCellH = 8;
constexpr int kGap = 3;

float s_level[kCols];

float Wrap01(float v) {
    float r = std::fmod(v, 1.0f);
    if (r < 0.0f) {
        r += 1.0f;
    }
    return r;
}

float Kick(float t) {
    const float down = std::exp(-Wrap01(t * 2.05f) * 7.0f);
    const float off = std::exp(-Wrap01(t * 2.05f + 0.5f) * 10.0f) * 0.35f;
    return down + off;
}

float Target(float t, int i) {
    const float mid = (kCols - 1) * 0.5f;
    const float side = std::fabs((i - mid) / mid);
    const float tw = std::sin(t * (6.0f + i * 0.73f) + i * 1.7f);
    const float flick = tw > 0.0f ? tw * tw : 0.0f;
    const float bass = Kick(t) * (1.0f - side * 0.45f);
    float v = 0.12f + bass * 0.72f + flick * (0.22f + side * 0.5f);
    if (v > 1.0f) {
        v = 1.0f;
    }
    return v;
}

uint16_t CellColor(int row, bool lit, bool tip) {
    if (!lit) {
        return Rgb565(32, 28, 46);
    }
    const float t = static_cast<float>(row) / static_cast<float>(kRows - 1);
    int r;
    int g;
    int b;
    if (t < 0.5f) {
        const float u = t / 0.5f;
        r = static_cast<int>(70 + (168 - 70) * u);
        g = static_cast<int>(196 + (64 - 196) * u);
        b = static_cast<int>(255 + (230 - 255) * u);
    } else {
        const float u = (t - 0.5f) / 0.5f;
        r = static_cast<int>(168 + (255 - 168) * u);
        g = static_cast<int>(64 + (48 - 64) * u);
        b = static_cast<int>(230 + (150 - 230) * u);
    }
    if (tip) {
        r = r + (255 - r) / 3;
        g = g + (255 - g) / 3;
        b = b + (255 - b) / 3;
    }
    return Rgb565(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b));
}

void FillRect(int x, int y, int w, int h, uint16_t color) {
    if (w <= 0 || h <= 0) {
        return;
    }
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x + w > kScreenW) {
        w = kScreenW - x;
    }
    if (y + h > kScreenH) {
        h = kScreenH - y;
    }
    if (w <= 0 || h <= 0) {
        return;
    }
    uint16_t* fb = display_fb();
    for (int row = 0; row < h; ++row) {
        uint16_t* dst = fb + (y + row) * kScreenW + x;
        for (int col = 0; col < w; ++col) {
            dst[col] = color;
        }
    }
}

}  // namespace

void bars_frame(float dt_sec) {
    if (dt_sec > 0.1f) {
        dt_sec = 0.1f;
    }
    static float s_time = 0;
    s_time += dt_sec;
    display_copy_bg(true);

    const int span_w = kCols * kCellW + (kCols - 1) * kGap;
    const int span_h = kRows * kCellH + (kRows - 1) * kGap;
    const int x0 = (kScreenW - span_w) / 2;
    const int y0 = (kScreenH - span_h) / 2;

    for (int i = 0; i < kCols; ++i) {
        const float target = Target(s_time, i);
        const float rate = target > s_level[i] ? 14.0f : 3.2f;
        float step = dt_sec * rate;
        if (step > 1.0f) {
            step = 1.0f;
        }
        s_level[i] += (target - s_level[i]) * step;
        int lit = 1 + static_cast<int>(s_level[i] * (kRows - 1));
        if (lit > kRows) {
            lit = kRows;
        }
        const int tip = kRows - lit;
        const int x = x0 + i * (kCellW + kGap);
        for (int row = 0; row < kRows; ++row) {
            const int y = y0 + row * (kCellH + kGap);
            const bool on = row >= tip;
            FillRect(x, y, kCellW, kCellH, CellColor(row, on, on && row == tip));
        }
    }
    display_flush_full();
}
