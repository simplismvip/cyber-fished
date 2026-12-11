#include "tree_scene.hpp"

#include "assets.hpp"
#include "blit.hpp"
#include "display.hpp"

#include <cmath>

namespace {

constexpr int kTreeX = 52;
constexpr int kTreeY = 17;

struct Lamp {
    int x;
    int y;
    float phase;
};

constexpr Lamp kLamps[] = {
    {112, 58, 0.0f},  {128, 74, 1.3f},  {108, 100, 2.2f}, {134, 108, 0.6f},
    {96, 124, 3.1f},  {122, 132, 1.7f}, {148, 136, 2.6f}, {88, 158, 0.4f},
    {116, 166, 2.9f}, {140, 178, 1.1f}, {104, 186, 3.4f}, {128, 120, 0.9f},
};

float Wrap(float v, float m) {
    float r = std::fmod(v, m);
    if (r < 0) {
        r += m;
    }
    return r;
}

void DrawLamps(float t) {
    const uint16_t color = Rgb565(255, 226, 150);
    for (const Lamp& lamp : kLamps) {
        const float wave = std::sin(t * 2.2f + lamp.phase);
        const float glow = 0.15f + 0.85f * (wave > 0.0f ? wave : 0.0f);
        const int rad = glow > 0.55f ? 2 : 1;
        fill_ellipse(lamp.x, lamp.y, rad, rad, color, static_cast<int>(40 + glow * 200));
    }
    const float pulse = 0.55f + 0.45f * (0.5f + 0.5f * std::sin(t * 1.4f));
    fill_ellipse(120, 30, 3, 3, Rgb565(255, 244, 214), static_cast<int>(160 * pulse));
}

void DrawSnow(float t) {
    const uint16_t color = Rgb565(230, 245, 255);
    for (int i = 0; i < 11; ++i) {
        const float speed = 7.0f + static_cast<float>(i % 4) * 3.0f;
        const float x = Wrap(18.0f + i * 23.0f + std::sin(t * 0.4f + i) * 6.0f, static_cast<float>(kScreenW));
        const float y = Wrap(i * 37.0f + t * speed, static_cast<float>(kScreenH + 8)) - 4.0f;
        const int rad = (i % 4 == 0) ? 2 : 1;
        fill_ellipse(static_cast<int>(x), static_cast<int>(y), rad, rad, color, i % 3 == 0 ? 230 : 180);
    }
}

}  // namespace

void tree_frame(float dt_sec) {
    static float s_time = 0;
    s_time += dt_sec;
    display_copy_bg(true);
    const Sprite* tree = assets_sprite(kSpTree);
    if (tree != nullptr) {
        blit_image(tree, kTreeX, kTreeY);
    }
    DrawLamps(s_time);
    DrawSnow(s_time);
    display_flush_full();
}
