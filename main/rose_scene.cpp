#include "rose_scene.hpp"

#include "display.hpp"

#include <cmath>

namespace {

constexpr int kCx = 120;
constexpr int kCy = 120;
constexpr int kPetals = 4;
constexpr int kSteps = 520;
constexpr int kRadius = 98;

struct Layer {
    float scale;
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

constexpr Layer kLayers[] = {
    {1.00f, 255, 214, 96},
    {0.78f, 255, 140, 170},
    {0.56f, 120, 210, 255},
    {0.34f, 255, 248, 220},
};

float s_spin = 0;

void Plot(int x, int y, uint16_t color) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    display_fb()[y * kScreenW + x] = color;
}

void Plot2(int x, int y, uint16_t color) {
    Plot(x, y, color);
    Plot(x + 1, y, color);
    Plot(x, y + 1, color);
}

void Line(int x0, int y0, int x1, int y1, uint16_t color) {
    const int dx = std::abs(x1 - x0);
    const int sx = x0 < x1 ? 1 : -1;
    const int dy = -std::abs(y1 - y0);
    const int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    while (true) {
        Plot2(x0, y0, color);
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

void DrawLayer(const Layer& layer, float spin, float breath) {
    const uint16_t color = Rgb565(layer.r, layer.g, layer.b);
    const float radius = kRadius * layer.scale * breath;
    int prev_x = 0;
    int prev_y = 0;
    bool has_prev = false;
    for (int i = 0; i <= kSteps; ++i) {
        const float petal = i * 6.2831853f / kSteps;
        const float rad = std::fabs(std::cos(kPetals * petal)) * radius;
        const float ang = petal + spin;
        const int x = kCx + static_cast<int>(rad * std::cos(ang));
        const int y = kCy + static_cast<int>(rad * std::sin(ang));
        if (has_prev) {
            Line(prev_x, prev_y, x, y, color);
        }
        prev_x = x;
        prev_y = y;
        has_prev = true;
    }
}

}  // namespace

void rose_frame(float dt_sec) {
    if (dt_sec > 0.1f) {
        dt_sec = 0.1f;
    }
    if (dt_sec < 0) {
        dt_sec = 0;
    }
    const float step = dt_sec > 0 ? dt_sec : 0.05f;
    s_spin += step * 0.85f;
    if (s_spin > 6.2831853f) {
        s_spin -= 6.2831853f;
    }
    const float breath = 1.0f + 0.03f * std::sin(s_spin * 2.0f);
    display_copy_bg(true);
    for (const Layer& layer : kLayers) {
        DrawLayer(layer, s_spin, breath);
    }
    display_flush_full();
}
