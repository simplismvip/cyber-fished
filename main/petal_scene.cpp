#include "petal_scene.hpp"

#include "display.hpp"

#include <cmath>

namespace {

constexpr int kCount = 12;

constexpr uint8_t kPal[4][3] = {
    {255, 170, 196},
    {255, 228, 236},
    {255, 206, 148},
    {255, 132, 168},
};

struct Petal {
    float home;
    float y;
    float phase;
    float amp;
    float vy;
    float spin;
    float spin_v;
    uint8_t tint;
};

Petal s_petals[kCount];
uint32_t s_rng = 0x5A0FEEu;
bool s_ready = false;

uint8_t Rnd() {
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return static_cast<uint8_t>(s_rng >> 16);
}

void Reset(Petal& petal, bool from_top) {
    petal.home = static_cast<float>(16 + (Rnd() % 208));
    petal.y = from_top ? static_cast<float>(-12 - (Rnd() % 48)) : static_cast<float>(Rnd() % 220);
    petal.phase = (Rnd() % 200) * 0.0314f;
    petal.amp = static_cast<float>(10 + (Rnd() % 16));
    petal.vy = static_cast<float>(18 + (Rnd() % 16));
    petal.spin = (Rnd() % 200) * 0.0314f;
    petal.spin_v = ((Rnd() & 1) ? 1.0f : -1.0f) * (0.7f + (Rnd() % 8) * 0.12f);
    petal.tint = static_cast<uint8_t>(Rnd() % 4);
}

void Plot(int x, int y, uint16_t color) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    display_fb()[y * kScreenW + x] = color;
}

void DrawPetal(float cx, float cy, float ang, int tint) {
    const float c = std::cos(ang);
    const float s = std::sin(ang);
    const uint8_t* col = kPal[tint];
    constexpr int kRy = 11;
    const int ix = static_cast<int>(cx);
    const int iy = static_cast<int>(cy);
    for (int dy = -kRy; dy <= kRy; ++dy) {
        for (int dx = -8; dx <= 8; ++dx) {
            const float lx = dx * c + dy * s;
            const float ly = -dx * s + dy * c;
            const float along = (ly / kRy + 1.0f) * 0.5f;
            const float half = 2.2f + 3.4f * std::sin(along * 3.14159f);
            if (half < 0.4f) {
                continue;
            }
            const float e = (lx * lx) / (half * half) + (ly * ly) / (kRy * kRy);
            if (e > 1.0f) {
                continue;
            }
            int r = col[0];
            int g = col[1];
            int b = col[2];
            if (e < 0.28f && along > 0.35f) {
                r = (r + 255) / 2;
                g = (g + 255) / 2;
                b = (b + 255) / 2;
            }
            Plot(ix + dx, iy + dy, Rgb565(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b)));
        }
    }
}

void Init() {
    for (Petal& petal : s_petals) {
        Reset(petal, false);
    }
    s_ready = true;
}

void Step(float dt) {
    for (Petal& petal : s_petals) {
        petal.y += petal.vy * dt;
        petal.phase += dt * 1.3f;
        petal.spin += petal.spin_v * dt;
        if (petal.y > 252.0f) {
            Reset(petal, true);
        }
    }
}

void Draw() {
    for (const Petal& petal : s_petals) {
        const float x = petal.home + std::sin(petal.phase) * petal.amp;
        DrawPetal(x, petal.y, petal.spin, petal.tint);
    }
}

}  // namespace

void petal_frame(float dt_sec) {
    if (!s_ready) {
        Init();
    }
    if (dt_sec > 0.1f) {
        dt_sec = 0.1f;
    }
    if (dt_sec < 0) {
        dt_sec = 0;
    }
    const float step = dt_sec > 0 ? dt_sec : 0.05f;
    display_copy_bg(true);
    Step(step);
    Draw();
    display_flush_full();
}
