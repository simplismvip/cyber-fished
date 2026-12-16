#include "dandelion_scene.hpp"

#include "display.hpp"

#include <algorithm>
#include <cmath>

namespace {

constexpr int kCx = 120;
constexpr int kCy = 96;
constexpr int kSeeds = 64;
constexpr float kLoop = 3.84f;
constexpr float kGolden = 3.14159265f * (3.0f - 2.2360679f);

constexpr uint16_t kStem = Rgb565(78, 104, 64);
constexpr uint16_t kStemHi = Rgb565(128, 150, 96);
constexpr uint16_t kCore = Rgb565(186, 142, 68);
constexpr uint16_t kCoreHi = Rgb565(232, 196, 110);
constexpr uint16_t kHair = Rgb565(236, 228, 206);
constexpr uint16_t kHairDim = Rgb565(150, 144, 128);
constexpr uint16_t kStalk = Rgb565(196, 176, 132);
constexpr uint16_t kStalkDim = Rgb565(110, 102, 86);

struct Seed {
    float z;
    float x;
    float y;
};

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

void Disk(int cx, int cy, int r, uint16_t color) {
    const int r2 = r * r;
    for (int y = cy - r; y <= cy + r; ++y) {
        for (int x = cx - r; x <= cx + r; ++x) {
            const int dx = x - cx;
            const int dy = y - cy;
            if (dx * dx + dy * dy <= r2) {
                Plot(x, y, color);
            }
        }
    }
}

uint16_t Fade(uint8_t r, uint8_t g, uint8_t b, float gain) {
    return Rgb565(static_cast<uint8_t>(r * gain), static_cast<uint8_t>(g * gain),
                  static_cast<uint8_t>(b * gain));
}

void DrawStem(float sway) {
    constexpr int kSteps = 28;
    const float x0 = 120;
    const float y0 = 108;
    const float x1 = 132 + sway;
    const float y1 = 232;
    const float cx = 104 + sway;
    int prev_x = static_cast<int>(x0);
    int prev_y = static_cast<int>(y0);
    for (int step = 1; step <= kSteps; ++step) {
        const float t = static_cast<float>(step) / kSteps;
        const float u = 1.0f - t;
        const float x = u * u * x0 + 2 * u * t * cx + t * t * x1;
        const float y = u * u * y0 + 2 * u * t * 168 + t * t * y1;
        const int ix = static_cast<int>(x);
        const int iy = static_cast<int>(y);
        Line(prev_x, prev_y, ix, iy, kStem);
        Line(prev_x + 1, prev_y, ix + 1, iy, kStemHi);
        prev_x = ix;
        prev_y = iy;
    }
}

void DrawHead(float spin) {
    Seed seeds[kSeeds];
    for (int i = 0; i < kSeeds; ++i) {
        const float y = 1.0f - (static_cast<float>(i) / (kSeeds - 1)) * 2.0f;
        const float ring = std::sqrt(std::max(0.0f, 1.0f - y * y));
        const float theta = kGolden * static_cast<float>(i) + spin;
        seeds[i].x = std::cos(theta) * ring;
        seeds[i].z = std::sin(theta) * ring;
        seeds[i].y = y;
    }
    std::sort(seeds, seeds + kSeeds, [](const Seed& a, const Seed& b) { return a.z < b.z; });
    for (const Seed& seed : seeds) {
        const bool back = seed.z < 0;
        const uint16_t hair = back ? kHairDim : kHair;
        const uint16_t stalk = back ? kStalkDim : kStalk;
        const float reach = 46.0f * (back ? 0.86f : 1.0f);
        const int sx = kCx + static_cast<int>(seed.x * reach);
        const int sy = kCy + static_cast<int>(seed.y * reach * 0.92f);
        Line(kCx, kCy, sx, sy, stalk);
        const int fluff = back ? 5 : 7;
        for (int k = 0; k < 6; ++k) {
            const float ang = k * 6.2831853f / 6.0f + spin * 0.2f;
            Line(sx, sy, sx + static_cast<int>(std::cos(ang) * fluff),
                 sy + static_cast<int>(std::sin(ang) * fluff * 0.85f), hair);
        }
    }
    Disk(kCx, kCy, 7, kCore);
    Disk(kCx - 2, kCy - 2, 3, kCoreHi);
}

void DrawFlyer(float age, int slot) {
    if (age < 0 || age > 1) {
        return;
    }
    const float gain = 0.45f + 0.55f * (1.0f - age);
    const uint16_t hair = Fade(236, 228, 206, gain);
    const uint16_t stalk = Fade(196, 176, 132, gain);
    const float base = -0.6f + slot * 0.55f;
    const float x = 120 + std::cos(base) * 40 + age * (70 + slot * 8);
    const float y = 96 + std::sin(base) * 34 - age * (78 + slot * 6) + std::sin(age * 9 + slot) * 6;
    const int ix = static_cast<int>(x);
    const int iy = static_cast<int>(y);
    const int fluff = 6 + static_cast<int>(age * 4);
    for (int k = 0; k < 7; ++k) {
        const float ang = k * 6.2831853f / 7.0f + age * 2;
        Line(ix, iy, ix + static_cast<int>(std::cos(ang) * fluff),
             iy + static_cast<int>(std::sin(ang) * fluff), hair);
    }
    Line(ix, iy, ix - 4, iy + 7, stalk);
}

}  // namespace

void dandelion_frame(float dt_sec) {
    if (dt_sec > 0.1f) {
        dt_sec = 0.1f;
    }
    if (dt_sec < 0) {
        dt_sec = 0;
    }
    s_time += dt_sec;
    if (s_time > 1000.0f) {
        s_time -= 1000.0f;
    }
    const float t = std::fmod(s_time, kLoop) / kLoop;
    const float sway = std::sin(t * 6.2831853f) * 2.0f;
    display_copy_bg(true);
    DrawStem(sway);
    DrawHead(t * 6.2831853f * 0.35f);
    for (int slot = 0; slot < 3; ++slot) {
        float age = t + slot / 3.0f;
        age -= std::floor(age);
        DrawFlyer(age, slot);
    }
    display_flush_full();
}
