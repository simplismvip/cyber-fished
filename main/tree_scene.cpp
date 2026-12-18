#include "tree_scene.hpp"

#include "display.hpp"
#include "fx.hpp"

#include <esp_log.h>
#include <esp_timer.h>

#include <cmath>
#include <cstring>

namespace {

constexpr const char* kTag = "tree";
constexpr float kTau = 6.283185307179586f;
// 预览 96 帧、每帧 70ms，转一整圈。
constexpr float kTurn = 6.72f;
constexpr float kFit = 0.80f;
constexpr float kScale = (208.0f / 279.0f) * kFit;
constexpr float kOriginY = 46.0f;
constexpr int kMaxLamps = 320;
constexpr int kBands = 14;
constexpr int kBandPts = 16;
constexpr uint16_t kWhite = Rgb565(255, 255, 255);

constexpr uint8_t kPalette[][3] = {
    {72, 229, 255}, {85, 255, 173}, {182, 255, 82}, {255, 230, 107},
    {255, 111, 207}, {255, 255, 255}, {105, 165, 255},
};
constexpr uint8_t kDust[][3] = {
    {57, 223, 255}, {113, 255, 191}, {213, 255, 120},
    {255, 241, 166}, {125, 170, 255}, {255, 255, 255},
};
constexpr uint8_t kWarm[][3] = {
    {255, 248, 220}, {255, 214, 96},
};
constexpr uint8_t kSpark[][3] = {
    {255, 236, 170}, {255, 250, 236}, {255, 120, 168}, {120, 220, 255}, {255, 170, 70},
};
constexpr int kFlakes[][4] = {
    {28, 18, 5, 40},  {196, 22, 6, 110}, {168, 70, 4, 220}, {40, 104, 5, 80},
    {210, 128, 7, 170}, {24, 156, 4, 280}, {188, 168, 5, 20}, {70, 40, 4, 140},
    {150, 16, 6, 240}, {108, 186, 4, 60},
};

struct Lamp {
    float angle;
    float span;
    float y;
    float phase;
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t turns;
    uint8_t raw;
    uint8_t hot;
};

struct Node {
    float angle;
    float span;
    float y;
};

struct Rng {
    uint32_t s;

    float Next() {
        s = s * 1664525u + 1013904223u;
        return static_cast<float>(s) / 4294967296.0f;
    }

    float Range(float a, float b) { return a + Next() * (b - a); }

    int Pick(int n) { return static_cast<int>(Next() * static_cast<float>(n)) % n; }
};

constexpr int kFlakeCount = 10;
Lamp s_lamps[kMaxLamps];
int s_count = 0;
Node s_band[kBands][kBandPts];
float s_flake_y[kFlakeCount];
float s_flake_rot[kFlakeCount];
float s_time = 0;
bool s_ready = false;
bool s_slow = false;

float PlaceY(float y) { return kOriginY + (y - 166.0f) * kScale; }

float Clamp(float v, float lo, float hi) {
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

Node Around(float x, float y, float radius) {
    const float span = radius * kScale < 1.0f ? 1.0f : radius * kScale;
    const float dx = (x - 240.0f) * kScale;
    Node node;
    node.angle = asinf(Clamp(dx / span, -1.0f, 1.0f));
    node.span = span;
    node.y = PlaceY(y);
    return node;
}

uint16_t Ink(uint8_t r, uint8_t g, uint8_t b, float bright) {
    auto scale = [bright](uint8_t c) {
        int v = static_cast<int>(c * bright);
        if (v > 255) {
            v = 255;
        }
        if (v < 0) {
            v = 0;
        }
        return static_cast<uint8_t>(v);
    };
    return Rgb565(scale(r), scale(g), scale(b));
}

void PlotF(float x, float y, uint16_t color) {
    Plot(static_cast<int>(lroundf(x)), static_cast<int>(lroundf(y)), color);
}

void LineF(float x0, float y0, float x1, float y1, uint16_t color) {
    const float adx = fabsf(x1 - x0);
    const float ady = fabsf(y1 - y0);
    int steps = static_cast<int>(adx > ady ? adx : ady);
    if (steps < 1) {
        steps = 1;
    }
    for (int s = 0; s <= steps; ++s) {
        const float u = static_cast<float>(s) / static_cast<float>(steps);
        PlotF(x0 + (x1 - x0) * u, y0 + (y1 - y0) * u, color);
    }
}

void AddLamp(const Node& node, float phase, uint8_t r, uint8_t g, uint8_t b, int turns, int radius, bool hot) {
    if (s_count >= kMaxLamps) {
        return;
    }
    if (radius < 2) {
        radius = 2;
    }
    if (radius > 4) {
        radius = 4;
    }
    s_lamps[s_count++] = {node.angle, node.span, node.y, phase, r, g, b, static_cast<uint8_t>(turns),
                          static_cast<uint8_t>(radius), static_cast<uint8_t>(hot ? 1 : 0)};
}

void AddPair(const Node& node, float phase, float back, uint8_t r, uint8_t g, uint8_t b, int turns, int radius, bool hot) {
    AddLamp(node, phase, r, g, b, turns, radius, hot);
    Node rear = node;
    rear.angle = kTau * 0.5f - node.angle;
    AddLamp(rear, phase + back, r, g, b, turns, radius, hot);
}

void ResetFlakes() {
    for (int i = 0; i < kFlakeCount; ++i) {
        s_flake_y[i] = static_cast<float>(kFlakes[i][1]);
        s_flake_rot[i] = kFlakes[i][3] / 100.0f;
    }
}

void StepFlakes(float dt) {
    if (dt < 0.0f) {
        dt = 0.0f;
    }
    if (dt > 0.1f) {
        dt = 0.1f;
    }
    for (int i = 0; i < kFlakeCount; ++i) {
        s_flake_y[i] += dt * (36.0f + static_cast<float>(i) * 4.0f);
        if (s_flake_y[i] >= 248.0f) {
            s_flake_y[i] = fmodf(s_flake_y[i], 248.0f);
        }
        s_flake_rot[i] += dt * (kTau / kTurn);
        if (s_flake_rot[i] >= kTau) {
            s_flake_rot[i] = fmodf(s_flake_rot[i], kTau);
        }
    }
}

void Build() {
    s_count = 0;
    ResetFlakes();
    Rng rng{20261217u};
    constexpr float kTop = 183.0f;
    constexpr float kBase = 445.0f;
    constexpr float kHeight = kBase - kTop;
    for (int layer = 0; layer < 8; ++layer) {
        const float y0 = kTop + layer * 31.0f;
        const float y1 = y0 + 48.0f < kBase - 5.0f ? y0 + 48.0f : kBase - 5.0f;
        const int count = 8 + layer;
        for (int i = 0; i < count; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(count - 1);
            const float y = y0 + (y1 - y0) * u;
            const float progress = (y - kTop) / kHeight;
            const float radius = 8.0f + progress * 119.0f;
            const float wave = sinf(u * 3.14159265f * 2.1f + layer * 0.82f);
            const float x = 240.0f + wave * radius * 0.88f + rng.Range(-2.8f, 2.8f);
            const float speed = rng.Range(0.8f, 2.5f);
            const float phase = rng.Range(0.0f, kTau);
            const uint8_t* rolled = kPalette[rng.Pick(7)];
            const bool warm = (i % 3) == 1;
            const uint8_t* color = warm ? kWarm[(layer + i) & 1] : rolled;
            AddPair(Around(x, y, radius * 0.88f), phase, 1.7f, color[0], color[1], color[2], speed > 1.6f ? 2 : 1, 3,
                    warm);
        }
    }
    for (int i = 0; i < 24; ++i) {
        const float y = kTop + rng.Range(8.0f, kHeight - 7.0f);
        const float progress = (y - kTop) / kHeight;
        const float radius = 7.0f + progress * 112.0f;
        const float x = 240.0f + rng.Range(-radius, radius);
        if (fabsf(x - 240.0f) > radius) {
            continue;
        }
        const float speed = rng.Range(0.5f, 2.0f);
        const float phase = rng.Range(0.0f, kTau);
        const uint8_t* color = kDust[rng.Pick(6)];
        AddPair(Around(x, y, radius), phase, 2.2f, color[0], color[1], color[2], speed > 1.3f ? 2 : 1, 2, false);
    }
    for (int layer = 0; layer < 7; ++layer) {
        const float y0 = 211.0f + layer * 31.0f;
        const float radius = 16.0f + layer * 14.0f;
        for (int k = 0; k < kBandPts; ++k) {
            const float u = static_cast<float>(k) / static_cast<float>(kBandPts - 1);
            const float y = y0 + u * 23.0f;
            const float x = 240.0f + sinf(u * kTau + layer * 0.8f) * radius;
            const Node node = Around(x, y, radius);
            s_band[layer * 2][k] = node;
            Node rear = node;
            rear.angle = kTau * 0.5f - node.angle;
            s_band[layer * 2 + 1][k] = rear;
        }
    }
}

void FillBlack() {
    std::memset(display_fb(), 0, static_cast<size_t>(kScreenW * kScreenH) * sizeof(uint16_t));
}

void Bulb(int x, int y, int radius, uint16_t color, uint16_t core) {
    uint16_t* fb = display_fb();
    const int r2 = radius * radius;
    for (int dy = -radius; dy <= radius; ++dy) {
        const int yy = y + dy;
        if (static_cast<unsigned>(yy) >= static_cast<unsigned>(kScreenH)) {
            continue;
        }
        uint16_t* row = fb + static_cast<size_t>(yy * kScreenW);
        for (int dx = -radius; dx <= radius; ++dx) {
            if (dx * dx + dy * dy > r2) {
                continue;
            }
            const int xx = x + dx;
            if (static_cast<unsigned>(xx) >= static_cast<unsigned>(kScreenW)) {
                continue;
            }
            row[xx] = (dx | dy) == 0 ? core : color;
        }
    }
}

void LampAt(float x, float y, uint8_t r, uint8_t g, uint8_t b, int radius, float bright) {
    const uint16_t color = Ink(r, g, b, bright);
    const float core_bright = bright + 0.45f > 1.0f ? 1.0f : bright + 0.45f;
    Bulb(static_cast<int>(lroundf(x)), static_cast<int>(lroundf(y)), radius, color, Ink(r, g, b, core_bright));
}

void Burst(int cx, int cy, float age) {
    if (age < 0.14f) {
        const float u = age / 0.14f;
        const float y = cy + 74.0f * (1.0f - u);
        PlotF(static_cast<float>(cx), y, Rgb565(255, 244, 210));
        PlotF(static_cast<float>(cx), y + 3.0f, Rgb565(255, 186, 80));
        PlotF(static_cast<float>(cx), y + 6.0f, Rgb565(255, 150, 60));
        return;
    }
    const float life = (age - 0.14f) / 0.86f;
    if (life >= 0.9f) {
        return;
    }
    const float fade = 0.4f > powf(1.0f - life, 1.1f) ? 0.4f : powf(1.0f - life, 1.1f);
    const float reach = 8.0f + life * 46.0f;
    for (int i = 0; i < 28; ++i) {
        const float ang = i * kTau / 28.0f + life * 0.15f;
        const float wobble = 0.66f + 0.34f * sinf(i * 1.7f);
        const float dist = reach * wobble;
        const float x = cx + cosf(ang) * dist;
        const float y = cy + sinf(ang) * dist * 0.82f + life * life * 16.0f;
        const uint8_t* spark = kSpark[i % 5];
        const uint16_t color = Ink(spark[0], spark[1], spark[2], fade);
        Bulb(static_cast<int>(lroundf(x)), static_cast<int>(lroundf(y)), 1, color, color);
        const uint16_t trail = Ink(spark[0], spark[1], spark[2], fade * 0.55f);
        PlotF(cx + cosf(ang) * dist * 0.72f, cy + sinf(ang) * dist * 0.58f + life * 6.0f, trail);
    }
}

void Flake(float cx, float cy, int radius, float rot) {
    const uint16_t color = Rgb565(232, 244, 255);
    const uint16_t arm = Rgb565(176, 206, 232);
    const float rad = static_cast<float>(radius);
    for (int k = 0; k < 6; ++k) {
        const float ang = rot + k * 3.14159265f / 3.0f;
        const float c = cosf(ang);
        const float s = sinf(ang);
        LineF(cx, cy, cx + c * rad, cy + s * rad, color);
        const float bx = cx + c * rad * 0.62f;
        const float by = cy + s * rad * 0.62f;
        const float branch = rad * 0.28f;
        LineF(bx, by, bx + cosf(ang + 0.7f) * branch, by + sinf(ang + 0.7f) * branch, arm);
        LineF(bx, by, bx + cosf(ang - 0.7f) * branch, by + sinf(ang - 0.7f) * branch, arm);
    }
    PlotF(cx, cy, color);
}

void DrawStar(float tick) {
    const float wave = 0.5f + 0.5f * sinf(tick * kTau * 4.0f);
    const float level = 0.82f + 0.18f * wave;
    const uint16_t color = Ink(255, 236, 120, level);
    const float cx = 120.0f;
    const float cy = PlaceY(181.0f) - 10.0f;
    const float arm = (8.0f + 2.0f * wave) * kFit;
    const float diag = arm * 0.68f;
    const float length[] = {arm, arm, diag, diag};
    const float ang[] = {0.0f, 1.5707963f, 0.78539816f, -0.78539816f};
    for (int i = 0; i < 4; ++i) {
        const float dx = cosf(ang[i]) * length[i];
        const float dy = sinf(ang[i]) * length[i];
        LineF(cx - dx, cy - dy, cx + dx, cy + dy, color);
    }
    PlotF(cx, cy, kWhite);
}

void Draw(float tick) {
    const float spin = tick * kTau;
    Burst(34, 52, fmodf(tick * 2.0f + 0.05f, 1.0f));
    Burst(206, 64, fmodf(tick * 2.0f + 0.48f, 1.0f));
    Burst(168, 28, fmodf(tick * 2.0f + 0.72f, 1.0f));
    const uint16_t band = Rgb565(70, 150, 120);
    for (int layer = 0; layer < kBands; ++layer) {
        float prev_x = 0;
        float prev_y = 0;
        for (int k = 0; k < kBandPts; ++k) {
            const Node& node = s_band[layer][k];
            const float turned = node.angle + spin;
            const float x = 120.0f + sinf(turned) * node.span;
            if (k > 0) {
                LineF(prev_x, prev_y, x, node.y, band);
            }
            prev_x = x;
            prev_y = node.y;
        }
    }
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < s_count; ++i) {
            const Lamp& lamp = s_lamps[i];
            const float turned = lamp.angle + spin;
            const float depth = cosf(turned);
            if ((pass == 0 && depth >= 0.0f) || (pass == 1 && depth < 0.0f)) {
                continue;
            }
            const float wave = 0.5f + 0.5f * sinf(tick * kTau * lamp.turns * 2.0f + lamp.phase);
            const float face = 0.78f + 0.22f * depth;
            const float glow = lamp.hot ? 0.78f + 0.22f * wave : 0.12f + 0.88f * wave;
            LampAt(120.0f + sinf(turned) * lamp.span, lamp.y, lamp.r, lamp.g, lamp.b, lamp.raw, glow * face);
        }
    }
    for (int i = 0; i < kFlakeCount; ++i) {
        Flake(static_cast<float>(kFlakes[i][0]), s_flake_y[i], kFlakes[i][2], s_flake_rot[i]);
    }
    DrawStar(tick);
}

}  // namespace

void tree_release() {
    s_ready = false;
    s_time = 0;
}

void tree_frame(float dt_sec) {
    const int64_t t0 = esp_timer_get_time();
    if (!s_ready) {
        Build();
        s_ready = true;
    }
    s_time += dt_sec;
    if (s_time >= kTurn) {
        s_time = fmodf(s_time, kTurn);
    }
    StepFlakes(dt_sec);
    FillBlack();
    Draw(s_time / kTurn);
    display_flush_full();
    const int64_t us = esp_timer_get_time() - t0;
    if (!s_slow && us > 45000) {
        s_slow = true;
        ESP_LOGW(kTag, "一帧 %lld us", static_cast<long long>(us));
    }
}
