#include "flower_scene.hpp"

#include "fx.hpp"

#include <cmath>
#include <cstring>

namespace {

constexpr int kPivotX = 120;
constexpr int kPivotY = 232;
constexpr float kTau = 6.2831853f;
constexpr float kPi = 3.1415926f;

constexpr uint16_t kRed = Rgb565(220, 36, 36);
constexpr uint16_t kYellow = Rgb565(255, 210, 48);
constexpr uint16_t kGreen = Rgb565(46, 168, 78);
constexpr uint16_t kLeaf = Rgb565(58, 176, 82);
constexpr uint16_t kVein = Rgb565(24, 110, 52);
constexpr uint16_t kSun = Rgb565(255, 156, 32);
constexpr uint16_t kRay = Rgb565(255, 186, 64);

struct Star {
    uint8_t x;
    uint8_t y;
    uint8_t phase;
    uint8_t radius;
};

constexpr Star kStars[] = {
    {188, 28, 0, 3}, {214, 78, 18, 2}, {168, 96, 36, 1}, {206, 150, 8, 2},
    {22, 188, 28, 2}, {48, 214, 44, 1}, {196, 206, 12, 1},
};

uint8_t s_tick = 0;

void Disc(int cx, int cy, int r, uint16_t color) {
    if (r <= 0) {
        Plot(cx, cy, color);
        return;
    }
    const int r2 = r * r;
    for (int y = cy - r; y <= cy + r; ++y) {
        const int yy = (y - cy) * (y - cy);
        for (int x = cx - r; x <= cx + r; ++x) {
            if ((x - cx) * (x - cx) + yy <= r2) {
                Plot(x, y, color);
            }
        }
    }
}

void Swing(float x, float y, float ang, int& ox, int& oy) {
    const float dx = x - kPivotX;
    const float dy = y - kPivotY;
    const float c = std::cos(ang);
    const float s = std::sin(ang);
    ox = kPivotX + static_cast<int>(dx * c - dy * s);
    oy = kPivotY + static_cast<int>(dx * s + dy * c);
}

void Ellipse(float cx, float cy, float rx, float ry, float tilt, uint16_t color) {
    const float c = std::cos(tilt);
    const float s = std::sin(tilt);
    const int bound = static_cast<int>(std::fmax(rx, ry) + 2.0f);
    const int ox = static_cast<int>(cx);
    const int oy = static_cast<int>(cy);
    const float rx2 = rx * rx;
    const float ry2 = ry * ry;
    for (int y = -bound; y <= bound; ++y) {
        for (int x = -bound; x <= bound; ++x) {
            const float lx = x * c + y * s;
            const float ly = -x * s + y * c;
            if (lx * lx / rx2 + ly * ly / ry2 <= 1.0f) {
                Plot(ox + x, oy + y, color);
            }
        }
    }
}

void StemAt(float t, float& x, float& y) {
    y = 132.0f + t * static_cast<float>(kPivotY - 132);
    x = 116.0f + std::sin(t * kPi) * 10.0f;
}

void DrawStem(float ang) {
    for (int i = 0; i <= 48; ++i) {
        const float t = static_cast<float>(i) / 48.0f;
        float x = 0;
        float y = 0;
        StemAt(t, x, y);
        int sx = 0;
        int sy = 0;
        Swing(x, y, ang, sx, sy);
        const int radius = 7 + static_cast<int>(std::sin(t * kPi) * 2.0f);
        Disc(sx, sy, radius, kGreen);
    }
}

void LeafGeom(float t, int side, float& root_x, float& root_y, float& tip_x, float& tip_y, float& direction) {
    StemAt(t, root_x, root_y);
    direction = side > 0 ? -0.7f : kPi + 0.7f;
    constexpr float kReach = 52.0f;
    tip_x = root_x + std::cos(direction) * kReach;
    tip_y = root_y + std::sin(direction) * kReach;
}

void DrawLeaf(float t, int side, float ang) {
    float root_x = 0;
    float root_y = 0;
    float tip_x = 0;
    float tip_y = 0;
    float direction = 0;
    LeafGeom(t, side, root_x, root_y, tip_x, tip_y, direction);
    const float mx = root_x + (tip_x - root_x) * 0.58f;
    const float my = root_y + (tip_y - root_y) * 0.58f;
    int cx = 0;
    int cy = 0;
    Swing(mx, my, ang, cx, cy);
    Ellipse(static_cast<float>(cx), static_cast<float>(cy), 28.0f, 13.0f, direction + ang, kLeaf);
}

void DrawVein(float t, int side, float ang) {
    float root_x = 0;
    float root_y = 0;
    float tip_x = 0;
    float tip_y = 0;
    float direction = 0;
    LeafGeom(t, side, root_x, root_y, tip_x, tip_y, direction);
    int x0 = 0;
    int y0 = 0;
    int x1 = 0;
    int y1 = 0;
    Swing(root_x + (tip_x - root_x) * 0.22f, root_y + (tip_y - root_y) * 0.22f, ang, x0, y0);
    Swing(root_x + (tip_x - root_x) * 0.78f, root_y + (tip_y - root_y) * 0.78f, ang, x1, y1);
    const int adx = std::abs(x1 - x0);
    const int ady = std::abs(y1 - y0);
    const int n = (adx > ady ? adx : ady) < 1 ? 1 : (adx > ady ? adx : ady);
    for (int i = 0; i <= n; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(n);
        Disc(static_cast<int>(x0 + (x1 - x0) * u), static_cast<int>(y0 + (y1 - y0) * u), 1, kVein);
    }
}

void DrawBloom(float ang) {
    for (int i = 0; i < 5; ++i) {
        const float petal = -kPi / 2.0f + static_cast<float>(i) * kTau / 5.0f;
        int px = 0;
        int py = 0;
        Swing(120.0f + std::cos(petal) * 34.0f, 78.0f + std::sin(petal) * 34.0f, ang, px, py);
        Disc(px, py, 26, kRed);
    }
    int hx = 0;
    int hy = 0;
    Swing(120.0f, 78.0f, ang, hx, hy);
    Disc(hx, hy, 14, kYellow);
}

void MiniFlower(int cx, int cy) {
    for (int i = 0; i < 5; ++i) {
        const float petal = -kPi / 2.0f + static_cast<float>(i) * kTau / 5.0f;
        Disc(cx + static_cast<int>(std::cos(petal) * 5.0f), cy + static_cast<int>(std::sin(petal) * 5.0f), 3, kYellow);
    }
    Disc(cx, cy, 2, kSun);
}

void DrawSun(float spin) {
    constexpr int kCx = 42;
    constexpr int kCy = 36;
    constexpr int kBody = 12;
    for (int i = 0; i < 8; ++i) {
        const float ray = spin + static_cast<float>(i) * kTau / 8.0f;
        const float x0 = kCx + std::cos(ray) * (kBody + 3);
        const float y0 = kCy + std::sin(ray) * (kBody + 3);
        const float x1 = kCx + std::cos(ray) * (kBody + 12);
        const float y1 = kCy + std::sin(ray) * (kBody + 12);
        for (int s = 0; s <= 12; ++s) {
            const float u = static_cast<float>(s) / 12.0f;
            Disc(static_cast<int>(x0 + (x1 - x0) * u), static_cast<int>(y0 + (y1 - y0) * u), 1, kRay);
        }
    }
    Disc(kCx, kCy, kBody, kSun);
}

void Twinkle(int frame) {
    for (const Star& star : kStars) {
        const int wave = (frame * 2 + star.phase) & 63;
        const int up = wave < 32 ? wave : 63 - wave;
        const int bri = 50 + up * 6;
        const uint16_t color = Rgb565(static_cast<uint8_t>(bri), static_cast<uint8_t>(bri * 5 / 6),
                                      static_cast<uint8_t>(bri / 3));
        const int arm = bri < 170 ? star.radius : star.radius + 1;
        for (int i = -arm; i <= arm; ++i) {
            Plot(star.x + i, star.y, color);
            Plot(star.x, star.y + i, color);
        }
        if (bri > 150) {
            Plot(star.x - 1, star.y - 1, color);
            Plot(star.x + 1, star.y - 1, color);
            Plot(star.x - 1, star.y + 1, color);
            Plot(star.x + 1, star.y + 1, color);
        }
    }
}

}  // namespace

void flower_frame(float dt_sec) {
    (void)dt_sec;
    const float phase = static_cast<float>(s_tick) * kTau / 48.0f;
    const float ang = std::sin(phase) * 0.12f;
    std::memset(display_fb(), 0, kScreenW * kScreenH * sizeof(uint16_t));
    DrawSun(phase * 0.5f);
    Twinkle(s_tick);
    MiniFlower(22, 150);
    DrawStem(ang);
    DrawLeaf(0.46f, -1, ang);
    DrawLeaf(0.54f, 1, ang);
    DrawVein(0.46f, -1, ang);
    DrawVein(0.54f, 1, ang);
    DrawBloom(ang);
    s_tick = static_cast<uint8_t>((s_tick + 1) % 48);
    display_flush_full();
}
