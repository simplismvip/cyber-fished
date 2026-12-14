#include "warp_scene.hpp"

#include "fx.hpp"

namespace {

constexpr int kStreaks = 150;
constexpr int kRings = 8;
constexpr int kFocal = 22;

struct Streak {
    uint8_t ang;
    uint8_t hue;
    int16_t z;
};

Streak s_streaks[kStreaks];
int16_t s_rings[kRings];
bool s_ready = false;

void Init() {
    for (int i = 0; i < kStreaks; ++i) {
        s_streaks[i].ang = static_cast<uint8_t>((i * 98) & 255);
        s_streaks[i].hue = static_cast<uint8_t>(i % 5);
        s_streaks[i].z = static_cast<int16_t>(41 + (i % 50) * 5);
    }
    for (int i = 0; i < kRings; ++i) {
        s_rings[i] = static_cast<int16_t>(141 + i * 159);
    }
    s_ready = true;
}

void DrawRing(int z) {
    if (z < 16) {
        return;
    }
    const int half = kFocal * 256 / z;
    if (half < 8 || half > 200) {
        return;
    }
    int bri = 40 + (half < 140 ? half : 140) * 7 / 10;
    if (bri > 255) {
        bri = 255;
    }
    const uint16_t color = Rgb565(static_cast<uint8_t>(bri / 3), static_cast<uint8_t>(bri / 2), static_cast<uint8_t>(bri));
    const int x0 = 120 - half;
    const int y0 = 120 - half;
    const int x1 = 120 + half;
    const int y1 = 120 + half;
    AddLine(x0, y0, x1, y0, color, 0);
    AddLine(x1, y0, x1, y1, color, 0);
    AddLine(x1, y1, x0, y1, color, 0);
    AddLine(x0, y1, x0, y0, color, 0);
}

void DrawStreak(Streak& streak) {
    streak.z = static_cast<int16_t>(streak.z - 4);
    if (streak.z < 28) {
        streak.z = static_cast<int16_t>(streak.z + 243);
    }
    const int z = streak.z;
    if (z < 16) {
        return;
    }
    int trail = 14;
    if (z < 90) {
        trail += 31;
    }
    const int r0 = kFocal * 256 / z;
    int r1 = kFocal * 256 / (z + trail);
    if (r1 < 6) {
        r1 = 6;
    }
    const int c = Cos256(streak.ang);
    const int s = Sin256(streak.ang);
    const int x0 = 120 + c * r0 / 127;
    const int y0 = 120 + s * r0 / 127;
    const int x1 = 120 + c * r1 / 127;
    const int y1 = 120 + s * r1 / 127;
    int near = 280 - z * 240 / 256;
    if (near < 0) {
        near = 0;
    }
    if (near > 255) {
        near = 255;
    }
    uint16_t color;
    if (streak.hue == 0) {
        color = Rgb565(static_cast<uint8_t>(near), static_cast<uint8_t>(near), 255);
    } else if (streak.hue == 1) {
        color = Rgb565(static_cast<uint8_t>(near), static_cast<uint8_t>(near * 85 / 100), 255);
    } else if (streak.hue == 2) {
        color = Rgb565(255, static_cast<uint8_t>(near * 70 / 100), static_cast<uint8_t>(near));
    } else {
        color = Rgb565(static_cast<uint8_t>(near * 75 / 100), static_cast<uint8_t>(near * 90 / 100), 255);
    }
    AddLine(x0, y0, x1, y1, color, z < 72 ? 1 : 0);
    if (z < 56) {
        AddPlot(x0, y0, Rgb565(255, 255, 255));
    }
}

}  // namespace

void warp_frame(float dt_sec) {
    (void)dt_sec;
    if (!s_ready) {
        Init();
    }
    display_copy_bg(true);
    for (int i = 0; i < kRings; ++i) {
        s_rings[i] = static_cast<int16_t>(s_rings[i] - 5);
        if (s_rings[i] < 56) {
            s_rings[i] = static_cast<int16_t>(s_rings[i] + 1229);
        }
        DrawRing(s_rings[i]);
    }
    for (Streak& streak : s_streaks) {
        DrawStreak(streak);
    }
    display_flush_full();
}
