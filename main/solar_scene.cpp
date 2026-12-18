#include "solar_scene.hpp"

#include "display.hpp"

#include <cmath>

namespace {

constexpr int kCx = 120;
constexpr int kCy = 104;
constexpr int kRadius = 80;
constexpr int kFlakes = 32;

struct Flake {
    float x;
    float y;
    float speed;
    int size;
};

Flake s_flakes[kFlakes];
bool s_ready = false;
float s_snow_y = 140.0f;
float s_fill = 0;

constexpr float kSnowThin = 140.0f;
constexpr float kSnowThick = 116.0f;
constexpr float kFillSec = 48.0f;
constexpr float kHoldSec = 2.4f;

bool Inside(int x, int y, int cx, int cy, int r) {
    const int dx = x - cx;
    const int dy = y - cy;
    return dx * dx + dy * dy <= r * r;
}

void Plot(int x, int y, uint16_t color) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    display_fb()[y * kScreenW + x] = color;
}

void FillTri(int apex_y, int height, int half, uint16_t color) {
    if (height < 1) {
        return;
    }
    for (int row = 0; row <= height; ++row) {
        const int span = half * row / height;
        const int y = apex_y + row;
        for (int x = kCx - span; x <= kCx + span; ++x) {
            if (Inside(x, y, kCx, kCy, kRadius - 6)) {
                Plot(x, y, color);
            }
        }
    }
}

void DrawTree(int ground) {
    const uint16_t trunk = Rgb565(110, 68, 40);
    for (int y = ground - 16; y <= ground; ++y) {
        for (int x = kCx - 3; x <= kCx + 3; ++x) {
            if (Inside(x, y, kCx, kCy, kRadius - 8)) {
                Plot(x, y, trunk);
            }
        }
    }
    // 尖在上、宽在下。上一版预览把每一层画反了。
    FillTri(ground - 58, 22, 13, Rgb565(52, 150, 86));
    FillTri(ground - 46, 24, 20, Rgb565(34, 118, 68));
    FillTri(ground - 32, 26, 27, Rgb565(22, 86, 54));
}

float SnowTop(float x) {
    return s_snow_y - 8.0f * std::cos((x - static_cast<float>(kCx)) / 46.0f);
}

void StepSnow(float dt) {
    s_fill += dt;
    if (s_fill < kFillSec) {
        const float t = s_fill / kFillSec;
        s_snow_y = kSnowThin + (kSnowThick - kSnowThin) * t;
    } else if (s_fill < kFillSec + kHoldSec) {
        s_snow_y = kSnowThick;
    } else {
        s_fill = 0;
        s_snow_y = kSnowThin;
    }
}

void DrawGlobe() {
    const uint16_t rim = Rgb565(214, 232, 244);
    const uint16_t glass = Rgb565(16, 22, 36);
    for (int y = kCy - kRadius - 2; y <= kCy + kRadius + 2; ++y) {
        for (int x = kCx - kRadius - 2; x <= kCx + kRadius + 2; ++x) {
            const int dx = x - kCx;
            const int dy = y - kCy;
            const int d2 = dx * dx + dy * dy;
            if (d2 > (kRadius + 1) * (kRadius + 1)) {
                continue;
            }
            if (d2 >= (kRadius - 3) * (kRadius - 3)) {
                Plot(x, y, rim);
            } else {
                Plot(x, y, glass);
            }
        }
    }

    DrawTree(kCy + 28);

    const uint16_t snow = Rgb565(206, 220, 232);
    const uint16_t snow_top = Rgb565(244, 248, 252);
    for (int y = kCy + 4; y <= kCy + kRadius - 4; ++y) {
        for (int x = kCx - kRadius; x <= kCx + kRadius; ++x) {
            if (!Inside(x, y, kCx, kCy, kRadius - 5)) {
                continue;
            }
            const float ground = SnowTop(static_cast<float>(x));
            if (static_cast<float>(y) >= ground) {
                Plot(x, y, static_cast<float>(y) < ground + 3.0f ? snow_top : snow);
            }
        }
    }

    const uint16_t flake = Rgb565(250, 252, 255);
    for (const Flake& item : s_flakes) {
        const int fx = static_cast<int>(item.x);
        const int fy = static_cast<int>(item.y);
        if (static_cast<float>(fy) >= SnowTop(item.x) - 1.0f) {
            continue;
        }
        for (int dy = -item.size; dy <= item.size; ++dy) {
            for (int dx = -item.size; dx <= item.size; ++dx) {
                if (std::abs(dx) + std::abs(dy) > item.size) {
                    continue;
                }
                if (Inside(fx + dx, fy + dy, kCx, kCy, kRadius - 8)) {
                    Plot(fx + dx, fy + dy, flake);
                }
            }
        }
    }

    for (int step = 200; step <= 330; step += 4) {
        const float rad = step * 3.1415926f / 180.0f;
        const int x = kCx + static_cast<int>(std::cos(rad) * 58.0f);
        const int y = kCy + static_cast<int>(std::sin(rad) * 58.0f);
        Plot(x, y, Rgb565(255, 255, 255));
        Plot(x, y - 1, Rgb565(255, 255, 255));
    }

    const uint16_t wood = Rgb565(42, 30, 28);
    const uint16_t wood_hi = Rgb565(96, 66, 48);
    for (int y = 178; y <= 216; ++y) {
        const int inset = y < 186 ? (186 - y) * 2 : (y > 208 ? (y - 208) : 0);
        for (int x = 52 + inset; x <= 188 - inset; ++x) {
            Plot(x, y, y >= 188 && y <= 208 && x >= 64 && x <= 176 ? wood_hi : wood);
        }
    }
    for (int y = 168; y <= 178; ++y) {
        const int half = 28 + (y - 168) * 4;
        for (int x = kCx - half; x <= kCx + half; ++x) {
            Plot(x, y, Rgb565(62, 44, 36));
        }
    }
}

void InitFlakes() {
    for (int i = 0; i < kFlakes; ++i) {
        const float ang = i * 2.399f;
        const float rad = 10.0f + static_cast<float>((i * 19) % 60);
        s_flakes[i].x = kCx + std::cos(ang) * rad;
        s_flakes[i].y = kCy - 62.0f + static_cast<float>((i * 29) % 100);
        s_flakes[i].speed = 10.0f + static_cast<float>(i % 5) * 3.0f;
        s_flakes[i].size = (i % 5 == 0) ? 2 : 1;
    }
    s_ready = true;
}

void StepFlakes(float dt) {
    for (Flake& item : s_flakes) {
        item.y += item.speed * dt;
        const int x = static_cast<int>(item.x);
        const int y = static_cast<int>(item.y);
        if (static_cast<float>(y) >= SnowTop(item.x) || !Inside(x, y, kCx, kCy, kRadius - 10)) {
            const float ang = item.x * 0.17f + item.speed;
            const float rad = 12.0f + std::fmod(item.speed * 7.0f, 52.0f);
            item.x = kCx + std::cos(ang) * rad;
            item.y = kCy - 64.0f;
        }
    }
}

}  // namespace

void solar_frame(float dt_sec) {
    if (!s_ready) {
        InitFlakes();
    }
    if (dt_sec > 0.1f) {
        dt_sec = 0.1f;
    }
    if (dt_sec < 0) {
        dt_sec = 0;
    }
    StepSnow(dt_sec);
    StepFlakes(dt_sec);
    display_copy_bg(true);
    DrawGlobe();
    display_flush_full();
}
