#include "count_scene.hpp"

#include "assets.hpp"
#include "display.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

constexpr int kPool = 176;
constexpr int kRing = 24;
constexpr float kTick = 1.0f;
constexpr int kTicks = 10;
constexpr float kFinale = 4.5f;
constexpr float kPeriod = kTicks * kTick + kFinale;
constexpr int kNumY = 120;

constexpr int8_t kRingX[kRing] = {64, 62, 55, 45, 32, 17, 0, -17, -32, -45, -55, -62, -64, -62, -55, -45, -32, -17, 0, 17, 32, 45, 55, 62};
constexpr int8_t kRingY[kRing] = {0, 17, 32, 45, 55, 62, 64, 62, 55, 45, 32, 17, 0, -17, -32, -45, -55, -62, -64, -62, -55, -45, -32, -17};

constexpr uint8_t kYear[5][3] = {
    {255, 210, 72}, {255, 250, 232}, {110, 216, 255}, {255, 72, 96}, {255, 150, 48},
};
constexpr uint8_t kBirth[5][3] = {
    {255, 126, 176}, {255, 214, 96}, {255, 246, 232}, {255, 78, 132}, {255, 176, 206},
};

struct Spark {
    int16_t x;
    int16_t y;
    int16_t vx;
    int16_t vy;
    uint8_t life;
    uint8_t tint;
};

Spark* s_sparks = nullptr;
uint32_t s_rng = 0xC0FFEEU;
float s_time = 0;
int s_mark = -1;
bool s_birth = false;

bool EnsureBuf() {
    if (s_sparks != nullptr) {
        return true;
    }
    s_sparks = static_cast<Spark*>(std::malloc(sizeof(Spark) * kPool));
    if (s_sparks != nullptr) {
        std::memset(s_sparks, 0, sizeof(Spark) * kPool);
    }
    return s_sparks != nullptr;
}

uint8_t Rnd() {
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return static_cast<uint8_t>(s_rng >> 16);
}

const uint8_t* Palette() { return s_birth ? &kBirth[0][0] : &kYear[0][0]; }

void Plot(int x, int y, uint16_t color) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    display_fb()[y * kScreenW + x] = color;
}

uint16_t Shade(int tint, int scale) {
    if (scale < 0) {
        scale = 0;
    } else if (scale > 255) {
        scale = 255;
    }
    const uint8_t* pal = Palette() + tint * 3;
    return Rgb565(static_cast<uint8_t>(pal[0] * scale / 255), static_cast<uint8_t>(pal[1] * scale / 255),
                  static_cast<uint8_t>(pal[2] * scale / 255));
}

int FindFree() {
    int oldest = 0;
    for (int i = 0; i < kPool; ++i) {
        if (s_sparks[i].life == 0) {
            return i;
        }
        if (s_sparks[i].life < s_sparks[oldest].life) {
            oldest = i;
        }
    }
    return oldest;
}

void Spawn(int x, int y, int ang, int speed, int tint, int life) {
    Spark& spark = s_sparks[FindFree()];
    spark.x = static_cast<int16_t>(x << 4);
    spark.y = static_cast<int16_t>(y << 4);
    spark.vx = static_cast<int16_t>(kRingX[ang] * speed / 64);
    spark.vy = static_cast<int16_t>(kRingY[ang] * speed / 64);
    spark.life = static_cast<uint8_t>(life);
    spark.tint = static_cast<uint8_t>(tint);
}

void Burst(int x, int y, int tint, int count, int speed) {
    for (int i = 0; i < count; ++i) {
        const int ang = (i * kRing / count + (Rnd() & 1)) % kRing;
        const int sp = speed + static_cast<int>(Rnd() % 21) - 8;
        Spawn(x, y, ang, sp, (tint + (i & 3)) % 5, 20 + static_cast<int>(Rnd() % 8));
    }
    for (int i = 0; i < count / 2; ++i) {
        Spawn(x, y, (i * 2) % kRing, speed / 2 + 8, 1, 12);
    }
}

void BoomAround(int cx, int cy) {
    Burst(cx, cy, 1, 28, 200);
    Burst(cx - 62, cy - 36, 0, 16, 156);
    Burst(cx + 62, cy - 28, 3, 16, 156);
    Burst(cx, cy - 58, s_birth ? 4 : 2, 14, 140);
}

void StepSparks() {
    for (int si = 0; si < kPool; ++si) {
        Spark& spark = s_sparks[si];
        if (spark.life == 0) {
            continue;
        }
        spark.x = static_cast<int16_t>(spark.x + spark.vx);
        spark.y = static_cast<int16_t>(spark.y + spark.vy);
        spark.vx = static_cast<int16_t>((spark.vx * 30) >> 5);
        spark.vy = static_cast<int16_t>((spark.vy * 30) >> 5);
        spark.vy = static_cast<int16_t>(spark.vy + 7);
        spark.life = static_cast<uint8_t>(spark.life - 1);
        if (spark.y > (250 << 4) || spark.x < (-16 << 4) || spark.x > (256 << 4)) {
            spark.life = 0;
        }
    }
}

void DrawSparks() {
    for (int si = 0; si < kPool; ++si) {
        const Spark& spark = s_sparks[si];
        if (spark.life == 0) {
            continue;
        }
        const int bri = spark.life * 14 > 255 ? 255 : spark.life * 14;
        for (int i = 0; i < 4; ++i) {
            const int scale = bri - i * 48;
            if (scale < 36) {
                continue;
            }
            const int x = (spark.x - spark.vx * i) >> 4;
            const int y = (spark.y - spark.vy * i) >> 4;
            const uint16_t color = Shade(spark.tint, scale);
            Plot(x, y, color);
            if (i == 0) {
                Plot(x + 1, y, color);
                Plot(x, y + 1, color);
                Plot(x - 1, y, Shade(spark.tint, scale / 2));
                Plot(x, y - 1, Shade(spark.tint, scale / 2));
            }
        }
    }
}

int PopScale(float u, int rest, int punch) {
    if (u < 0.12f) {
        return rest + punch - static_cast<int>(punch * 0.12f * (u / 0.12f));
    }
    if (u < 0.30f) {
        const float t = (u - 0.12f) / 0.18f;
        return rest + static_cast<int>(punch * (0.88f * (1.0f - t * t) - 0.18f * t));
    }
    if (u < 0.46f) {
        const float t = (u - 0.30f) / 0.16f;
        return rest - punch / 6 + static_cast<int>((punch / 6.0f) * t);
    }
    return rest;
}

float Hop(float u) {
    if (u >= 0.42f) {
        return 0.0f;
    }
    return -15.0f * std::sin(u / 0.42f * 3.1415926f);
}

void DrawPop(const char* text, int size, int cy, uint16_t glow, uint16_t ink, float u, int rest, int punch, int bold) {
    const int scale = PopScale(u, rest, punch);
    const int y = cy + static_cast<int>(Hop(u));
    const uint16_t face = u < 0.08f ? Rgb565(255, 255, 255) : ink;
    if (bold > 0) {
        font_draw_pop(text, size, kScreenW / 2, y, glow, scale, bold + 2);
    } else {
        font_draw_pop(text, size, kScreenW / 2, y, glow, scale + 18, 0);
    }
    font_draw_pop(text, size, kScreenW / 2, y, face, scale, bold);
}

void Run(float dt_sec, bool entered, bool birth) {
    if (!EnsureBuf()) {
        return;
    }
    if (entered) {
        s_time = 0;
        s_mark = -1;
        s_birth = birth;
        std::memset(s_sparks, 0, sizeof(Spark) * kPool);
    }
    s_birth = birth;
    float step = dt_sec > 0.0f ? dt_sec : 0.05f;
    if (step > 0.1f) {
        step = 0.1f;
    }
    s_time += step;
    const float cycle = std::fmod(s_time, kPeriod);
    const bool finale = cycle >= kTicks * kTick;
    const int tick = finale ? kTicks : static_cast<int>(cycle / kTick);
    const float local = finale ? cycle - kTicks * kTick : cycle - tick * kTick;
    const int phase = finale ? 100 + static_cast<int>(local / 0.32f) : tick;
    if (phase != s_mark) {
        s_mark = phase;
        if (!finale) {
            BoomAround(kScreenW / 2, kNumY);
        } else if (phase == 100) {
            BoomAround(kScreenW / 2, kNumY);
            Burst(40, 40, 0, 16, 170);
            Burst(200, 46, 3, 16, 170);
            Burst(36, 176, 2, 14, 150);
            Burst(204, 170, 4, 14, 150);
        } else {
            const int x = 24 + static_cast<int>(Rnd() % 192);
            const int lower = (Rnd() & 1) != 0;
            const int y = lower ? 150 + static_cast<int>(Rnd() % 64) : 18 + static_cast<int>(Rnd() % 72);
            Burst(x, y, static_cast<int>(Rnd() % 5), 16, 160);
            const int x2 = 24 + static_cast<int>(Rnd() % 192);
            const int y2 = (Rnd() & 1) != 0 ? 150 + static_cast<int>(Rnd() % 64) : 18 + static_cast<int>(Rnd() % 72);
            Burst(x2, y2, static_cast<int>(Rnd() % 5), 12, 140);
        }
    }

    StepSparks();
    display_copy_bg(true);
    DrawSparks();
    if (!finale) {
        char text[16];
        std::snprintf(text, sizeof(text), "%d", 10 - tick);
        const uint16_t glow = s_birth ? Rgb565(255, 96, 150) : Rgb565(255, 176, 48);
        const uint16_t ink = s_birth ? Rgb565(255, 236, 244) : Rgb565(255, 246, 220);
        DrawPop(text, 2, kNumY, glow, ink, local, 500, 150, 2);
    } else {
        const uint16_t glow = s_birth ? Rgb565(255, 110, 164) : Rgb565(255, 186, 64);
        const uint16_t ink = s_birth ? Rgb565(255, 228, 238) : Rgb565(255, 244, 210);
        const int scale = PopScale(local, 256, 24);
        const int y = kNumY + static_cast<int>(Hop(local));
        const char* words = s_birth ? "生日快乐" : "新年快乐";
        const uint16_t face = local < 0.08f ? Rgb565(255, 255, 255) : ink;
        font_draw_pop(words, 3, kScreenW / 2, y, glow, scale, 2);
        font_draw_pop(words, 3, kScreenW / 2, y, face, scale, 1);
    }
    display_flush_full();
}

}  // namespace

void count_release() {
    std::free(s_sparks);
    s_sparks = nullptr;
}

void count_year_frame(float dt_sec, bool entered) { Run(dt_sec, entered, false); }

void count_birth_frame(float dt_sec, bool entered) { Run(dt_sec, entered, true); }
