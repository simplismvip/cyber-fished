#include "firework_scene.hpp"

#include "display.hpp"

#include <cstdlib>
#include <cstring>

namespace {

constexpr int kMotes = 96;
constexpr int kRing = 24;

constexpr int8_t kRingX[kRing] = {64, 62, 55, 45, 32, 17, 0, -17, -32, -45, -55, -62, -64, -62, -55, -45, -32, -17, 0, 17, 32, 45, 55, 62};
constexpr int8_t kRingY[kRing] = {0, 17, 32, 45, 55, 62, 64, 62, 55, 45, 32, 17, 0, -17, -32, -45, -55, -62, -64, -62, -55, -45, -32, -17};

constexpr uint8_t kPal[5][3] = {
    {255, 214, 96}, {255, 248, 226}, {255, 96, 148}, {110, 220, 255}, {255, 136, 48},
};

struct Mote {
    int16_t x;
    int16_t y;
    int16_t vx;
    int16_t vy;
    uint8_t life;
    uint8_t tint;
    uint8_t kind;
};

Mote* s_motes = nullptr;
uint32_t s_rng = 0xA5F00Du;
int s_gap = 1;
bool s_ready = false;

bool EnsureBuf() {
    if (s_motes != nullptr) {
        return true;
    }
    s_motes = static_cast<Mote*>(std::malloc(sizeof(Mote) * kMotes));
    if (s_motes != nullptr) {
        std::memset(s_motes, 0, sizeof(Mote) * kMotes);
    }
    return s_motes != nullptr;
}

uint8_t Rnd() {
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return static_cast<uint8_t>(s_rng >> 16);
}

int FindFree() {
    for (int i = 0; i < kMotes; ++i) {
        if (s_motes[i].kind == 0) {
            return i;
        }
    }
    return -1;
}

void Plot(int x, int y, uint16_t color) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    display_fb()[y * kScreenW + x] = color;
}

void FillDisc(int cx, int cy, int radius, uint16_t color) {
    const int r2 = radius * radius;
    for (int dy = -radius; dy <= radius; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
            if (dx * dx + dy * dy <= r2) {
                Plot(cx + dx, cy + dy, color);
            }
        }
    }
}

uint16_t Shade(int tint, int scale) {
    if (scale < 0) {
        scale = 0;
    }
    if (scale > 255) {
        scale = 255;
    }
    return Rgb565(static_cast<uint8_t>(kPal[tint][0] * scale / 255), static_cast<uint8_t>(kPal[tint][1] * scale / 255),
                  static_cast<uint8_t>(kPal[tint][2] * scale / 255));
}

void SpawnSpark(int x, int y, int ang, int speed, int tint, int life) {
    const int slot = FindFree();
    if (slot < 0) {
        return;
    }
    Mote& spark = s_motes[slot];
    spark.kind = 2;
    spark.x = static_cast<int16_t>(x);
    spark.y = static_cast<int16_t>(y);
    spark.vx = static_cast<int16_t>(kRingX[ang] * speed / 64);
    spark.vy = static_cast<int16_t>(kRingY[ang] * speed / 64);
    spark.life = static_cast<uint8_t>(life);
    spark.tint = static_cast<uint8_t>(tint);
}

void Explode(Mote& rocket) {
    const int x = rocket.x;
    const int y = rocket.y;
    const int tint = rocket.tint;
    const bool willow = tint == 4;
    const int speed = willow ? 70 : 104;
    const int count = willow ? 26 : 32;
    for (int k = 0; k < count; ++k) {
        const int ang = (k * kRing / count + (Rnd() & 1)) % kRing;
        const int sp = speed + static_cast<int>(Rnd() % 24) - 8;
        SpawnSpark(x, y, ang, sp, tint, willow ? 46 : 36);
    }
    for (int k = 0; k < 12; ++k) {
        SpawnSpark(x, y, (k * 2) % kRing, speed / 2 + 10, 1, 22);
    }
    rocket.kind = 3;
    rocket.life = 5;
    rocket.x = static_cast<int16_t>(x);
    rocket.y = static_cast<int16_t>(y);
    rocket.tint = tint;
}

void Launch() {
    const int slot = FindFree();
    if (slot < 0) {
        return;
    }
    Mote& rocket = s_motes[slot];
    rocket.kind = 1;
    rocket.x = static_cast<int16_t>((40 + (Rnd() % 160)) << 4);
    rocket.y = static_cast<int16_t>(226 << 4);
    rocket.vx = static_cast<int16_t>((static_cast<int>(Rnd() % 5) - 2) << 3);
    rocket.vy = static_cast<int16_t>(-((12 + (Rnd() % 4)) << 4));
    rocket.life = static_cast<uint8_t>(14 + (Rnd() % 5));
    rocket.tint = static_cast<uint8_t>(Rnd() % 5);
}

void Step() {
    for (int i = 0; i < kMotes; ++i) {
        Mote& mote = s_motes[i];
        if (mote.kind == 0) {
            continue;
        }
        if (mote.kind == 3) {
            mote.life = static_cast<uint8_t>(mote.life - 1);
            if (mote.life == 0) {
                mote.kind = 0;
            }
            continue;
        }
        mote.x = static_cast<int16_t>(mote.x + mote.vx);
        mote.y = static_cast<int16_t>(mote.y + mote.vy);
        if (mote.kind == 2) {
            mote.vx = static_cast<int16_t>((mote.vx * 30) >> 5);
            mote.vy = static_cast<int16_t>((mote.vy * 30) >> 5);
            mote.vy = static_cast<int16_t>(mote.vy + (mote.tint == 4 ? 14 : 8));
        } else {
            mote.vy = static_cast<int16_t>(mote.vy + 8);
        }
        if (mote.life > 0) {
            mote.life = static_cast<uint8_t>(mote.life - 1);
        }
        const bool off = mote.y > (252 << 4) || mote.x < (-12 << 4) || mote.x > (252 << 4);
        if (mote.kind == 1 && (mote.life == 0 || mote.y < (12 << 4))) {
            Explode(mote);
        } else if (mote.life == 0 || off) {
            mote.kind = 0;
        }
    }
    s_gap -= 1;
    if (s_gap <= 0) {
        Launch();
        if ((Rnd() % 3) == 0) {
            Launch();
        }
        s_gap = 12 + static_cast<int>(Rnd() % 8);
    }
}

void DrawStreak(const Mote& mote, int steps) {
    for (int i = 0; i < steps; ++i) {
        int scale = 150 + mote.life * 3 - i * 28;
        if (mote.kind == 1) {
            scale = 255 - i * 40;
        }
        if (scale < 70) {
            continue;
        }
        const int x = (mote.x - mote.vx * i) >> 4;
        const int y = (mote.y - mote.vy * i) >> 4;
        const uint16_t color = Shade(mote.tint, scale);
        Plot(x, y, color);
        Plot(x + 1, y, color);
        Plot(x, y + 1, color);
        if (i == 0) {
            const uint16_t glow = Shade(mote.tint, scale / 2);
            Plot(x - 1, y, glow);
            Plot(x, y - 1, glow);
            Plot(x + 1, y + 1, glow);
        }
    }
}

void Draw() {
    for (int i = 0; i < kMotes; ++i) {
        const Mote& mote = s_motes[i];
        if (mote.kind == 2) {
            DrawStreak(mote, 4);
        }
    }
    for (int i = 0; i < kMotes; ++i) {
        const Mote& mote = s_motes[i];
        if (mote.kind == 1) {
            DrawStreak(mote, 4);
        } else if (mote.kind == 3) {
            FillDisc(mote.x >> 4, mote.y >> 4, mote.life + 4, Shade(mote.tint, 255));
            FillDisc(mote.x >> 4, mote.y >> 4, 2, Rgb565(255, 250, 230));
        }
    }
}

}  // namespace

void firework_release() {
    std::free(s_motes);
    s_motes = nullptr;
    s_ready = false;
}

void firework_frame(float dt_sec) {
    (void)dt_sec;
    if (!EnsureBuf()) {
        return;
    }
    if (!s_ready) {
        std::memset(s_motes, 0, sizeof(Mote) * kMotes);
        s_gap = 1;
        s_ready = true;
    }
    display_copy_bg(true);
    Step();
    Draw();
    display_flush_full();
}
