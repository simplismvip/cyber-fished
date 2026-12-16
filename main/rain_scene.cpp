#include "rain_scene.hpp"

#include "fx.hpp"

namespace {

constexpr int kDrops = 40;
constexpr int kMainMax = 16;
constexpr int kForkMax = 7;
constexpr int kForkSlots = 4;

struct Drop {
    int16_t x;
    int16_t y;
    uint8_t len;
    uint8_t spd;
    uint8_t mode;
    uint8_t age;
};

Drop s_drops[kDrops];
int16_t s_mx[kMainMax];
int16_t s_my[kMainMax];
int s_main_n = 0;
int16_t s_fx[kForkSlots][kForkMax];
int16_t s_fy[kForkSlots][kForkMax];
int s_fork_n[kForkSlots] = {};
int s_bolt_life = 0;
int s_bolt_wait = 12;
bool s_super = false;
int s_since_super = 2;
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

void ClampX(int& x) {
    if (x < 8) {
        x = 8;
    } else if (x > 231) {
        x = 231;
    }
}

void SpawnFork(int slot, int x, int y, bool big) {
    const int dir = s_rng.Upto(2) == 0 ? -1 : 1;
    s_fx[slot][0] = static_cast<int16_t>(x);
    s_fy[slot][0] = static_cast<int16_t>(y);
    int n = 1;
    for (int i = 1; i < kForkMax; ++i) {
        x += dir * (big ? 14 + s_rng.Upto(16) : 8 + s_rng.Upto(12));
        y += big ? 16 + s_rng.Upto(12) : 10 + s_rng.Upto(8);
        ClampX(x);
        if (y > 236) {
            y = 236;
        }
        s_fx[slot][n] = static_cast<int16_t>(x);
        s_fy[slot][n] = static_cast<int16_t>(y);
        ++n;
        if (!big && i >= 3 && s_rng.Upto(2) == 0) {
            break;
        }
    }
    s_fork_n[slot] = n;
}

void SpawnBolt() {
    ++s_since_super;
    s_super = s_since_super >= 3;
    if (s_super) {
        s_since_super = 0;
    }
    int x = s_super ? 16 + s_rng.Upto(208) : 36 + s_rng.Upto(168);
    int y = 0;
    const int y_end = s_super ? 236 : 222;
    s_main_n = 0;
    s_mx[s_main_n] = static_cast<int16_t>(x);
    s_my[s_main_n] = 0;
    ++s_main_n;
    for (int i = 0; i < kForkSlots; ++i) {
        s_fork_n[i] = 0;
    }
    int forks = 0;
    const int fork_cap = s_super ? kForkSlots : 2;
    while (s_main_n < kMainMax && y < y_end - 8) {
        int kick = s_rng.Upto(s_super ? 41 : 29) - (s_super ? 20 : 14);
        if (s_rng.Upto(s_super ? 3 : 5) == 0) {
            kick += s_rng.Upto(2) == 0 ? -28 : 28;
        }
        if (x < 24) {
            kick += 14;
        } else if (x > 216) {
            kick -= 14;
        }
        x += kick;
        ClampX(x);
        y += (s_super ? 16 : 14) + s_rng.Upto(s_super ? 14 : 12);
        if (y > y_end) {
            y = y_end;
        }
        s_mx[s_main_n] = static_cast<int16_t>(x);
        s_my[s_main_n] = static_cast<int16_t>(y);
        ++s_main_n;
        if (forks < fork_cap && y > 24 && y < 190 && s_rng.Upto(s_super ? 2 : 4) == 0) {
            SpawnFork(forks, x, y, s_super);
            ++forks;
        }
        if (y >= y_end) {
            break;
        }
    }
    if (s_super && forks < 2 && s_main_n >= 4) {
        SpawnFork(forks, s_mx[2], s_my[2], true);
        ++forks;
        SpawnFork(forks, s_mx[s_main_n / 2], s_my[s_main_n / 2], true);
    }
    s_bolt_life = s_super ? 8 : 6;
    s_bolt_wait = 16 + s_rng.Upto(18);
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

void BoltSeg(int x0, int y0, int x1, int y1, uint16_t glow, uint16_t core, bool halo) {
    if (halo) {
        Line(x0 - 1, y0, x1 - 1, y1, glow);
        Line(x0 + 1, y0, x1 + 1, y1, glow);
    }
    Line(x0, y0, x1, y1, core);
}

void FatSeg(int x0, int y0, int x1, int y1, int radius, uint16_t glow, uint16_t core) {
    for (int d = -radius; d <= radius; ++d) {
        if (d == 0) {
            continue;
        }
        Line(x0 + d, y0, x1 + d, y1, glow);
    }
    Line(x0, y0, x1, y1, core);
}

void Wash(uint16_t color) {
    uint16_t* fb = display_fb();
    for (int i = 0; i < kScreenW * kScreenH; ++i) {
        fb[i] = color;
    }
}

void DrawForks(uint16_t glow, uint16_t core, bool halo) {
    for (int f = 0; f < kForkSlots; ++f) {
        for (int i = 0; i < s_fork_n[f] - 1; ++i) {
            BoltSeg(s_fx[f][i], s_fy[f][i], s_fx[f][i + 1], s_fy[f][i + 1], glow, core, halo);
        }
    }
}

void DrawSuper() {
    const int life = s_bolt_life;
    if (life == 7 || life == 4 || life == 2) {
        return;
    }
    const bool peak = life >= 8;
    const bool hot = life >= 5;
    if (peak) {
        Wash(Rgb565(255, 255, 255));
    } else if (life == 6) {
        Wash(Rgb565(186, 210, 255));
    }
    const uint16_t core = Rgb565(255, 255, 255);
    const uint16_t glow = hot ? Rgb565(214, 230, 255) : Rgb565(130, 160, 210);
    const int radius = peak ? 4 : (hot ? 3 : 1);
    for (int i = 0; i < s_main_n - 1; ++i) {
        FatSeg(s_mx[i], s_my[i], s_mx[i + 1], s_my[i + 1], radius, glow, core);
    }
    DrawForks(hot ? Rgb565(170, 200, 255) : Rgb565(80, 110, 170),
              hot ? Rgb565(245, 248, 255) : Rgb565(170, 190, 220), hot);
}

void DrawBolt() {
    if (s_bolt_life <= 0 || s_main_n < 2) {
        return;
    }
    if (s_super) {
        DrawSuper();
        return;
    }
    // 亮、灭、再亮，最后剩一帧残光。中间空帧才像打闪，不像一直亮着的线。
    if (s_bolt_life == 5 || s_bolt_life == 2) {
        return;
    }
    const bool hot = s_bolt_life >= 4;
    const uint16_t core = hot ? Rgb565(255, 255, 255) : Rgb565(200, 214, 235);
    const uint16_t glow = hot ? Rgb565(186, 214, 255) : Rgb565(90, 120, 170);
    for (int i = 0; i < s_main_n - 1; ++i) {
        BoltSeg(s_mx[i], s_my[i], s_mx[i + 1], s_my[i + 1], glow, core, hot);
    }
    DrawForks(hot ? Rgb565(140, 176, 230) : Rgb565(50, 70, 120),
              hot ? Rgb565(236, 244, 255) : Rgb565(150, 170, 200), false);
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
            const auto w = static_cast<uint8_t>(bri);
            const uint16_t color = Rgb565(w, w, w);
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
