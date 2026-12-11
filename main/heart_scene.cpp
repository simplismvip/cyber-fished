#include "heart_scene.hpp"

#include "display.hpp"

#include <cmath>

namespace {

constexpr int kCx = 120;
constexpr int kCy = 132;
constexpr float kTau = 6.2831853f;
constexpr float kBase = 5.05f;
constexpr int kSteps = 280;
constexpr int kSparks = 8;

float s_time = 0;

void Plot(int x, int y, uint16_t color) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    display_fb()[y * kScreenW + x] = color;
}

void Line(int x0, int y0, int x1, int y1, uint16_t color) {
    const int dx = std::abs(x1 - x0);
    const int sx = x0 < x1 ? 1 : -1;
    const int dy = -std::abs(y1 - y0);
    const int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    while (true) {
        Plot(x0, y0, color);
        Plot(x0 + 1, y0, color);
        Plot(x0, y0 + 1, color);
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

void HeartPoint(float t, float scale, int& x, int& y) {
    const float s = std::sin(t);
    const float hx = 16.0f * s * s * s;
    const float hy = 13.0f * std::cos(t) - 5.0f * std::cos(2.0f * t) - 2.0f * std::cos(3.0f * t) - std::cos(4.0f * t);
    x = kCx + static_cast<int>(hx * scale);
    y = kCy - static_cast<int>(hy * scale);
}

void DrawOutline(float scale, uint16_t color) {
    int prev_x = 0;
    int prev_y = 0;
    bool has_prev = false;
    for (int i = 0; i <= kSteps; ++i) {
        int x = 0;
        int y = 0;
        HeartPoint(i * kTau / kSteps, scale, x, y);
        if (has_prev) {
            Line(prev_x, prev_y, x, y, color);
        }
        prev_x = x;
        prev_y = y;
        has_prev = true;
    }
}

float Beat(float time_sec) {
    const float p = std::fmod(time_sec, 1.15f) / 1.15f;
    auto hump = [](float x, float width) {
        if (x < 0.0f || x > width) {
            return 0.0f;
        }
        return std::sin(x / width * 3.1415926f);
    };
    return 0.075f * hump(p, 0.14f) + 0.045f * hump(p - 0.18f, 0.12f);
}

}  // namespace

void heart_frame(float dt_sec) {
    float step = dt_sec > 0.0f ? dt_sec : 0.05f;
    if (step > 0.1f) {
        step = 0.1f;
    }
    s_time += step;
    const float scale = kBase * (1.0f + Beat(s_time));

    display_copy_bg(true);
    DrawOutline(scale, Rgb565(255, 64, 112));
    DrawOutline(scale * 0.82f, Rgb565(255, 186, 206));
    for (int i = 0; i < kSparks; ++i) {
        const float wave = std::sin(s_time * 3.2f + i * 1.3f);
        if (wave < 0.15f) {
            continue;
        }
        const int bri = static_cast<int>(80 + wave * 175);
        int x = 0;
        int y = 0;
        HeartPoint(i * kTau / kSparks, scale * 0.96f, x, y);
        const uint16_t color = Rgb565(255, static_cast<uint8_t>(bri), static_cast<uint8_t>(170 + bri / 5));
        Plot(x, y, color);
        Plot(x + 1, y, color);
        Plot(x, y + 1, color);
        Plot(x - 1, y, color);
        Plot(x, y - 1, color);
    }
    display_flush_full();
}
