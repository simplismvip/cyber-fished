#include "rain_scene.hpp"

#include "fx.hpp"

namespace {

constexpr int kDrops = 40;
constexpr int kBoltN = 8;

struct Drop {
    int16_t x;
    int16_t y;
    uint8_t len;
    uint8_t spd;
    uint8_t mode;
    uint8_t age;
};

Drop s_drops[kDrops];
int16_t s_bx[kBoltN];
int16_t s_by[kBoltN];
int s_bolt_n = 0;
int s_bolt_life = 0;
int s_bolt_wait = 50;
int s_wind = 0;
int s_wind_target = 1;
uint16_t s_tick = 0;
Rng s_rng{0xA11A01u};
bool s_ready = false;

void ResetDrop(Drop& drop, bool from_top) {
    drop.mode = 0;
    drop.age = 0;
    drop.len = static_cast<uint8_t>(8 + s_rng.Upto(9));
    drop.spd = static_cast<uint8_t>(96 + s_rng.Upto(80));
    drop.x = static_cast<int16_t>(s_rng.Upto(kScreenW) << 4);
    if (from_top) {
        drop.y = static_cast<int16_t>(-s_rng.Upto(80) << 4);
    } else {
        drop.y = static_cast<int16_t>(s_rng.Upto(kScreenH) << 4);
    }
}

void Init() {
    for (Drop& drop : s_drops) {
        ResetDrop(drop, false);
    }
    s_ready = true;
}

void SpawnBolt() {
    int x = 24 + s_rng.Upto(190);
    int y = 0;
    s_bolt_n = 6 + s_rng.Upto(3);
    for (int i = 0; i < s_bolt_n; ++i) {
        s_bx[i] = static_cast<int16_t>(x);
        s_by[i] = static_cast<int16_t>(y);
        x += s_rng.Upto(48) - 24;
        if (x < 8) {
            x = 8;
        } else if (x > 232) {
            x = 232;
        }
        y += 26 + s_rng.Upto(16);
        if (y > 228) {
            y = 228;
            s_bolt_n = i + 1;
            break;
        }
    }
    s_bolt_life = 3;
    s_bolt_wait = 80 + s_rng.Upto(70);
}

void Step() {
    ++s_tick;
    if ((s_tick % 80) == 0) {
        s_wind_target = s_rng.Upto(7) - 3;
    }
    if ((s_tick % 4) == 0) {
        if (s_wind < s_wind_target) {
            ++s_wind;
        } else if (s_wind > s_wind_target) {
            --s_wind;
        }
    }
    for (Drop& drop : s_drops) {
        if (drop.mode == 0) {
            drop.y = static_cast<int16_t>(drop.y + drop.spd);
            int x = drop.x + s_wind * 3;
            constexpr int kSpan = kScreenW << 4;
            if (x < 0) {
                x += kSpan;
            } else if (x >= kSpan) {
                x -= kSpan;
            }
            drop.x = static_cast<int16_t>(x);
            const int py = drop.y >> 4;
            const int floor_y = 196 + ((drop.x >> 4) & 15);
            if (py >= floor_y) {
                drop.mode = 1;
                drop.age = 0;
                drop.y = static_cast<int16_t>(floor_y << 4);
            }
        } else {
            drop.age = static_cast<uint8_t>(drop.age + 1);
            if (drop.age > 10) {
                ResetDrop(drop, true);
            }
        }
    }
    if (s_bolt_life > 0) {
        --s_bolt_life;
    } else if (s_bolt_wait > 0) {
        --s_bolt_wait;
    } else {
        SpawnBolt();
    }
}

void Streak(int x, int y, int len) {
    for (int i = 0; i < len; ++i) {
        const int px = x + s_wind * i / 5;
        const int py = y - i;
        int t = 255 - i * 180 / len;
        if (t < 70) {
            t = 70;
        }
        const uint16_t color = Rgb565(static_cast<uint8_t>(t * 2 / 3), static_cast<uint8_t>(t * 4 / 5), static_cast<uint8_t>(t));
        Plot(px, py, color);
        if (i < 2) {
            Plot(px + 1, py, color);
        }
    }
}

void DrawBolt() {
    if (s_bolt_life <= 0 || s_bolt_n < 2) {
        return;
    }
    const bool hot = s_bolt_life > 1;
    const uint16_t core = hot ? Rgb565(245, 248, 255) : Rgb565(140, 160, 200);
    const uint16_t glow = hot ? Rgb565(90, 130, 220) : Rgb565(40, 60, 110);
    for (int i = 0; i < s_bolt_n - 1; ++i) {
        Line(s_bx[i], s_by[i], s_bx[i + 1], s_by[i + 1], glow);
        Line(s_bx[i] + 1, s_by[i], s_bx[i + 1] + 1, s_by[i + 1], glow);
        Line(s_bx[i], s_by[i], s_bx[i + 1], s_by[i + 1], core);
    }
}

void Draw() {
    for (const Drop& drop : s_drops) {
        const int x = drop.x >> 4;
        const int y = drop.y >> 4;
        if (drop.mode == 0) {
            Streak(x, y, drop.len);
        } else {
            int bri = 210 - drop.age * 16;
            if (bri < 40) {
                bri = 40;
            }
            const uint16_t color = Rgb565(static_cast<uint8_t>(bri * 3 / 4), static_cast<uint8_t>(bri), 255);
            FlatOval(x, y, 2 + drop.age, 1 + drop.age / 2, color);
        }
    }
    DrawBolt();
}

}  // namespace

void rain_frame(float dt_sec) {
    (void)dt_sec;
    if (!s_ready) {
        Init();
    }
    display_copy_bg(true);
    Step();
    Draw();
    display_flush_full();
}
