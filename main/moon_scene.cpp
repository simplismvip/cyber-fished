#include "moon_scene.hpp"

#include "display.hpp"

#include <cmath>

namespace {

constexpr int kCx = 120;
constexpr int kCy = 112;
constexpr int kRadius = 70;

struct Crater {
    int8_t x;
    int8_t y;
    int8_t r;
};

constexpr Crater kCraters[] = {
    {21, -12, 8}, {-24, 12, 6}, {3, 27, 9}, {-12, -27, 5}, {30, 18, 5}, {-33, -9, 5},
};

constexpr uint8_t kStars[][3] = {
    {18, 20, 10},  {52, 16, 80},  {196, 22, 30}, {224, 36, 140}, {16, 78, 200},  {28, 150, 60},
    {18, 210, 170}, {70, 224, 20}, {168, 222, 110}, {214, 206, 40}, {228, 150, 190}, {210, 86, 90},
    {176, 18, 150}, {96, 20, 220}, {40, 188, 250}, {188, 168, 70},
};

uint16_t s_phase = 9000;
uint16_t s_twinkle = 0;

int Isqrt(int n) {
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

void Plot(int x, int y, uint16_t color) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    display_fb()[y * kScreenW + x] = color;
}

bool InCrater(int dx, int dy) {
    for (const Crater& crater : kCraters) {
        const int x = dx - crater.x;
        const int y = dy - crater.y;
        if (x * x + y * y <= crater.r * crater.r) {
            return true;
        }
    }
    return false;
}

void DrawStars() {
    for (const auto& star : kStars) {
        const int wave = static_cast<uint8_t>((s_twinkle >> 6) + star[2]);
        const int dist = wave > 128 ? 256 - wave : wave;
        int bri = 50 + (128 - dist);
        if (bri > 220) {
            bri = 220;
        }
        Plot(star[0], star[1], Rgb565(static_cast<uint8_t>(bri), static_cast<uint8_t>(bri), static_cast<uint8_t>(bri * 15 / 16)));
        if (dist < 28) {
            const uint16_t glow = Rgb565(static_cast<uint8_t>(bri / 3), static_cast<uint8_t>(bri / 3), static_cast<uint8_t>(bri / 3));
            Plot(star[0] - 1, star[1], glow);
            Plot(star[0] + 1, star[1], glow);
            Plot(star[0], star[1] - 1, glow);
            Plot(star[0], star[1] + 1, glow);
        }
    }
}

void DrawMoon() {
    const int cosine = static_cast<int>(std::cos(s_phase * 6.2831853f / 65536.0f) * 32767.0f);
    const bool waxing = s_phase < 32768;
    const uint16_t earth = Rgb565(58, 66, 92);
    const uint16_t lit = Rgb565(255, 244, 210);
    const uint16_t crater = Rgb565(214, 188, 142);
    for (int dy = -kRadius; dy <= kRadius; ++dy) {
        const int span = Isqrt(kRadius * kRadius - dy * dy);
        const int edge = cosine * span / 32767;
        for (int dx = -span; dx <= span; ++dx) {
            const bool bright = waxing ? dx >= edge : dx <= -edge;
            uint16_t color = earth;
            if (bright) {
                color = InCrater(dx, dy) ? crater : lit;
            }
            Plot(kCx + dx, kCy + dy, color);
        }
    }
}

}  // namespace

void moon_frame(float dt_sec) {
    (void)dt_sec;
    display_copy_bg(true);
    DrawStars();
    DrawMoon();
    s_phase = static_cast<uint16_t>(s_phase + 320);
    s_twinkle = static_cast<uint16_t>(s_twinkle + 200);
    display_flush_full();
}
