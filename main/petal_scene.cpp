#include "petal_scene.hpp"

#include "display.hpp"

#include <cmath>

namespace {

constexpr int kCount = 12;
constexpr int kRy = 11;

constexpr uint16_t kPal[] = {
    Rgb565(255, 170, 196),
    Rgb565(255, 228, 236),
    Rgb565(255, 206, 148),
    Rgb565(255, 132, 168),
};

constexpr uint16_t kHi[] = {
    Rgb565(255, 212, 226),
    Rgb565(255, 242, 246),
    Rgb565(255, 230, 200),
    Rgb565(255, 194, 212),
};

// half(ly) = 2.2 + 3.4 * sin(((ly/kRy)+1)*0.5 * pi)，定点 8.8
int16_t s_half88[kRy * 2 + 1];
// 1/half^2，定点 16.16，供椭圆判定
int32_t s_inv_half2[kRy * 2 + 1];
bool s_lut_ready = false;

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

void BuildLut() {
    for (int ly = -kRy; ly <= kRy; ++ly) {
        const float along = (static_cast<float>(ly) / kRy + 1.0f) * 0.5f;
        float half = 2.2f + 3.4f * std::sin(along * 3.14159f);
        if (half < 0.4f) {
            half = 0.4f;
        }
        const int idx = ly + kRy;
        s_half88[idx] = static_cast<int16_t>(half * 256.0f + 0.5f);
        s_inv_half2[idx] = static_cast<int32_t>((65536.0f) / (half * half) + 0.5f);
    }
    s_lut_ready = true;
}

void Plot(int x, int y, uint16_t color) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    display_fb()[y * kScreenW + x] = color;
}

// 与旧版同形：局部椭圆叶 + 高光；改为局部扫描 + 查表，避免逐像素 sin/除法。
void DrawPetal(float cx, float cy, float ang, int tint) {
    const int c = static_cast<int>(std::cos(ang) * 256.0f);
    const int s = static_cast<int>(std::sin(ang) * 256.0f);
    const uint16_t color = kPal[tint];
    const uint16_t hi = kHi[tint];
    const int ix = static_cast<int>(cx);
    const int iy = static_cast<int>(cy);
    constexpr int32_t kInvRy2 = 65536 / (kRy * kRy);  // 16.16

    for (int ly = -kRy; ly <= kRy; ++ly) {
        const int idx = ly + kRy;
        const int half88 = s_half88[idx];
        if (half88 < 102) {  // < 0.4
            continue;
        }
        const int ihalf = (half88 + 255) >> 8;
        const int32_t inv_h2 = s_inv_half2[idx];
        const int32_t ly_term = (ly * ly) * kInvRy2;  // 16.16
        for (int lx = -ihalf; lx <= ihalf; ++lx) {
            // e = lx^2/half^2 + ly^2/kRy^2  （16.16）
            const int32_t e = ((lx * lx) * inv_h2) + ly_term;
            if (e > 65536) {
                continue;
            }
            const int dx = (lx * c - ly * s) >> 8;
            const int dy = (lx * s + ly * c) >> 8;
            const bool highlight = (e < 18350 && ly > static_cast<int>(-0.3f * kRy));  // e<0.28, along>0.35
            Plot(ix + dx, iy + dy, highlight ? hi : color);
        }
    }
}

void Init() {
    if (!s_lut_ready) {
        BuildLut();
    }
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
