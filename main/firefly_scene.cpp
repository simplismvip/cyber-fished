#include "firefly_scene.hpp"

#include "display.hpp"

namespace {

constexpr int kFlies = 9;

struct Fly {
    int16_t x;
    int16_t y;
    int16_t vx;
    int16_t vy;
    uint8_t phase;
    uint8_t blink;
    uint8_t mode;
    uint8_t timer;
};

Fly s_flies[kFlies];
uint32_t s_rng = 0xF17E1u;
bool s_ready = false;

uint8_t Rnd() {
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return static_cast<uint8_t>(s_rng >> 16);
}

int16_t ClampSpeed(int v) {
    if (v > 12) {
        return 12;
    }
    if (v < -12) {
        return -12;
    }
    return static_cast<int16_t>(v);
}

void Retarget(Fly& fly) {
    if ((Rnd() % 3) == 0) {
        fly.mode = 1;
        fly.vx = 0;
        fly.vy = 0;
        fly.timer = static_cast<uint8_t>(12 + (Rnd() % 18));
        return;
    }
    fly.mode = 0;
    fly.vx = ClampSpeed((static_cast<int>(Rnd() % 13) - 6) * 2);
    fly.vy = ClampSpeed((static_cast<int>(Rnd() % 13) - 6) * 2);
    if (fly.vx == 0 && fly.vy == 0) {
        fly.vx = 8;
    }
    fly.timer = static_cast<uint8_t>(28 + (Rnd() % 36));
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

constexpr uint8_t kHome[kFlies][2] = {
    {40, 36}, {120, 28}, {196, 48}, {28, 110}, {100, 96}, {180, 120}, {48, 180}, {130, 200}, {200, 176},
};

void Init() {
    for (int i = 0; i < kFlies; ++i) {
        Fly& fly = s_flies[i];
        fly.x = static_cast<int16_t>(kHome[i][0] << 4);
        fly.y = static_cast<int16_t>(kHome[i][1] << 4);
        fly.phase = Rnd();
        fly.blink = static_cast<uint8_t>(5 + (i % 4));
        Retarget(fly);
    }
    s_ready = true;
}

void Step() {
    for (Fly& fly : s_flies) {
        fly.phase = static_cast<uint8_t>(fly.phase + fly.blink + (fly.mode == 1 ? 2 : 0));
        if (fly.mode == 0) {
            fly.x = static_cast<int16_t>(fly.x + fly.vx);
            fly.y = static_cast<int16_t>(fly.y + fly.vy);
            if ((fly.timer % 12) == 0) {
                fly.vx = ClampSpeed(fly.vx + static_cast<int>(Rnd() % 5) - 2);
                fly.vy = ClampSpeed(fly.vy + static_cast<int>(Rnd() % 5) - 2);
            }
        }
        if (fly.x < (18 << 4)) {
            fly.x = 18 << 4;
            fly.vx = static_cast<int16_t>(fly.vx < 0 ? -fly.vx : fly.vx);
        } else if (fly.x > (220 << 4)) {
            fly.x = 220 << 4;
            fly.vx = static_cast<int16_t>(fly.vx > 0 ? -fly.vx : fly.vx);
        }
        if (fly.y < (18 << 4)) {
            fly.y = 18 << 4;
            fly.vy = static_cast<int16_t>(fly.vy < 0 ? -fly.vy : fly.vy);
        } else if (fly.y > (220 << 4)) {
            fly.y = 220 << 4;
            fly.vy = static_cast<int16_t>(fly.vy > 0 ? -fly.vy : fly.vy);
        }
        if (fly.timer > 0) {
            fly.timer = static_cast<uint8_t>(fly.timer - 1);
        }
        if (fly.timer == 0) {
            Retarget(fly);
        }
    }
}

void DrawFly(const Fly& fly) {
    const int x = fly.x >> 4;
    const int y = fly.y >> 4;
    int dist = fly.phase;
    if (dist > 128) {
        dist = 256 - dist;
    }
    const bool hot = dist < 40;
    const int core = hot ? 255 - dist * 4 : 70;
    const int halo = hot ? 170 - dist * 3 : 36;
    const int radius = hot ? 8 - dist / 10 : 3;
    FillDisc(x, y, radius, Rgb565(static_cast<uint8_t>(halo * 2 / 3), static_cast<uint8_t>(halo), static_cast<uint8_t>(halo / 4)));
    FillDisc(x, y, hot ? 2 : 1, Rgb565(static_cast<uint8_t>(core), static_cast<uint8_t>(core), static_cast<uint8_t>(core / 3)));
}

void Draw() {
    for (const Fly& fly : s_flies) {
        DrawFly(fly);
    }
}

}  // namespace

void firefly_frame(float dt_sec) {
    (void)dt_sec;
    if (!s_ready) {
        Init();
    }
    display_copy_bg(true);
    Step();
    Draw();
    display_flush_full();
}
