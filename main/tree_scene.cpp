#include "tree_scene.hpp"

#include "display.hpp"

#include <cstdlib>
#include <cstring>

namespace {

constexpr int kTw = 64;
constexpr int kTh = 64;
constexpr int kTn = kTw * kTh;
constexpr int kTop = 6;
constexpr int kBot = 60;
constexpr int kBulbs = 36;
constexpr int kFlakes = 24;
constexpr int kScale = 3;
constexpr int kOx = (kScreenW - kTw * kScale) / 2;
constexpr int kOy = (kScreenH - kTh * kScale) / 2 + 8;
constexpr uint8_t kBrightness = 220;

constexpr int16_t kSinQ15[256] = {
    0,     804,   1608,  2410,  3212,  4011,  4808,  5602,  6393,  7179,  7962,  8739,  9512,  10278, 11039, 11793,
    12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530, 18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
    23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790, 27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
    30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971, 32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757,
    32767, 32757, 32728, 32678, 32609, 32521, 32412, 32285, 32137, 31971, 31785, 31580, 31356, 31113, 30852, 30571,
    30273, 29956, 29621, 29268, 28898, 28510, 28105, 27683, 27245, 26790, 26319, 25832, 25329, 24811, 24279, 23731,
    23170, 22594, 22005, 21403, 20787, 20159, 19519, 18868, 18204, 17530, 16846, 16151, 15446, 14732, 14010, 13279,
    12539, 11793, 11039, 10278, 9512,  8739,  7962,  7179,  6393,  5602,  4808,  4011,  3212,  2410,  1608,  804,
    0,     -804,  -1608, -2410, -3212, -4011, -4808, -5602, -6393, -7179, -7962, -8739, -9512, -10278, -11039, -11793,
    -12539, -13279, -14010, -14732, -15446, -16151, -16846, -17530, -18204, -18868, -19519, -20159, -20787, -21403, -22005, -22594,
    -23170, -23731, -24279, -24811, -25329, -25832, -26319, -26790, -27245, -27683, -28105, -28510, -28898, -29268, -29621, -29956,
    -30273, -30571, -30852, -31113, -31356, -31580, -31785, -31971, -32137, -32285, -32412, -32521, -32609, -32678, -32728, -32757,
    -32767, -32757, -32728, -32678, -32609, -32521, -32412, -32285, -32137, -31971, -31785, -31580, -31356, -31113, -30852, -30571,
    -30273, -29956, -29621, -29268, -28898, -28510, -28105, -27683, -27245, -26790, -26319, -25832, -25329, -24811, -24279, -23731,
    -23170, -22594, -22005, -21403, -20787, -20159, -19519, -18868, -18204, -17530, -16846, -16151, -15446, -14732, -14010, -13279,
    -12539, -11793, -11039, -10278, -9512, -8739, -7962, -7179, -6393, -5602, -4808, -4011, -3212, -2410, -1608, -804,
};

struct Bulb {
    uint8_t x;
    uint8_t y;
    uint8_t ph;
    uint8_t col[3];
};

struct Flake {
    int16_t x;
    int16_t y;
    uint16_t phase;
    uint16_t drift;
    int8_t vx;
    int8_t vy;
};

int16_t SinQ15(uint16_t angle) { return kSinQ15[static_cast<uint8_t>(angle >> 8)]; }

uint32_t s_rng = 0x1234567;
uint8_t* s_shape = nullptr;
uint8_t* s_tint = nullptr;
uint8_t* s_base_g = nullptr;
Bulb s_bulbs[kBulbs];
Flake s_flakes[kFlakes];
uint16_t s_tick = 0;
uint16_t s_breath = 0;
bool s_ready = false;

bool EnsureBuf() {
    if (s_shape != nullptr) {
        return true;
    }
    s_shape = static_cast<uint8_t*>(std::malloc(kTn));
    s_tint = static_cast<uint8_t*>(std::malloc(kTn));
    s_base_g = static_cast<uint8_t*>(std::malloc(kTn));
    return s_shape && s_tint && s_base_g;
}

uint8_t Rnd8() {
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return static_cast<uint8_t>(s_rng >> 16);
}

int HalfWidth(int y) {
    const int t = y - kTop;
    int hw = 1 + (t * 26) / (kBot - kTop);
    hw += ((t & 3) < 2) ? 1 : -1;
    if (hw < 1) {
        hw = 1;
    }
    return hw;
}

void PlotCell(int x, int y, uint8_t r, uint8_t g, uint8_t b) {
    if (static_cast<unsigned>(x) >= kTw || static_cast<unsigned>(y) >= kTh) {
        return;
    }
    const uint16_t color = Rgb565(r, g, b);
    const int x0 = kOx + x * kScale;
    const int y0 = kOy + y * kScale;
    uint16_t* fb = display_fb();
    for (int dy = 0; dy < kScale; ++dy) {
        uint16_t* row = fb + (y0 + dy) * kScreenW + x0;
        for (int dx = 0; dx < kScale; ++dx) {
            row[dx] = color;
        }
    }
}

void PlaceFlake(Flake& flake, bool from_top);

void InitTree() {
    if (!EnsureBuf()) {
        return;
    }
    std::memset(s_shape, 0, kTn);
    for (int y = kTop; y <= kBot; ++y) {
        const int hw = HalfWidth(y);
        for (int x = (kTw / 2) - hw; x <= (kTw / 2) + hw; ++x) {
            if (x >= 0 && x < kTw) {
                s_shape[y * kTw + x] = 1;
            }
        }
    }
    for (int y = kBot + 1; y < kTh; ++y) {
        for (int x = (kTw / 2) - 2; x <= (kTw / 2) + 2; ++x) {
            if (x >= 0 && x < kTw) {
                s_shape[y * kTw + x] = 2;
            }
        }
    }
    for (int i = 0; i < kTn; ++i) {
        s_tint[i] = Rnd8();
        s_base_g[i] = static_cast<uint8_t>(18 + s_tint[i] / 8);
    }

    constexpr uint8_t kCol[4][3] = {
        {255, 214, 150},
        {255, 96, 72},
        {255, 186, 90},
        {130, 220, 255},
    };
    for (int i = 0; i < kBulbs; ++i) {
        const int y = kTop + 2 + (i * (kBot - kTop - 4)) / (kBulbs - 1);
        const int hw = HalfWidth(y) - 1;
        const int ang = (i * 65536 / 9) & 65535;
        const int dx = (static_cast<int32_t>(SinQ15(static_cast<uint16_t>(ang))) * hw) >> 15;
        int x = kTw / 2 + dx;
        if (x < 0) {
            x = 0;
        }
        if (x >= kTw) {
            x = kTw - 1;
        }
        s_shape[y * kTw + x] = 0;
        s_bulbs[i].x = static_cast<uint8_t>(x);
        s_bulbs[i].y = static_cast<uint8_t>(y);
        s_bulbs[i].ph = static_cast<uint8_t>(i * 24);
        for (int c = 0; c < 3; ++c) {
            s_bulbs[i].col[c] = kCol[i & 3][c];
        }
    }
    for (Flake& flake : s_flakes) {
        PlaceFlake(flake, false);
    }
}

void PlotBlend(int x, int y, int alpha) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH || alpha <= 0) {
        return;
    }
    if (alpha > 255) {
        alpha = 255;
    }
    uint16_t* pixel = display_fb() + y * kScreenW + x;
    const uint16_t dst = *pixel;
    const int dr5 = (dst >> 11) & 31;
    const int dg6 = (dst >> 5) & 63;
    const int db5 = dst & 31;
    const int dr = (dr5 << 3) | (dr5 >> 2);
    const int dg = (dg6 << 2) | (dg6 >> 4);
    const int db = (db5 << 3) | (db5 >> 2);
    constexpr int kSr = 255;
    constexpr int kSg = 255;
    constexpr int kSb = 255;
    const int r = (kSr * alpha + dr * (255 - alpha)) >> 8;
    const int g = (kSg * alpha + dg * (255 - alpha)) >> 8;
    const int b = (kSb * alpha + db * (255 - alpha)) >> 8;
    *pixel = Rgb565(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b));
}

void PlotFlake(int x, int y, int alpha) {
    PlotBlend(x, y, alpha);
    const int halo = alpha / 4;
    PlotBlend(x - 1, y, halo);
    PlotBlend(x + 1, y, halo);
    PlotBlend(x, y - 1, halo);
    PlotBlend(x, y + 1, halo);
}

int SnowAlpha(int y) {
    if (y < 16) {
        return y * 255 / 16;
    }
    if (y < 150) {
        return 255;
    }
    if (y >= 228) {
        return 0;
    }
    return (228 - y) * 255 / 78;
}

void PlaceFlake(Flake& flake, bool newborn) {
    flake.x = static_cast<int16_t>((6 + (Rnd8() % 228)) << 4);
    flake.vx = static_cast<int8_t>((Rnd8() % 9) - 4);
    flake.vy = static_cast<int8_t>(8 + (Rnd8() % 8));
    flake.phase = static_cast<uint16_t>((Rnd8() << 8) | Rnd8());
    flake.drift = static_cast<uint16_t>(1400 + (Rnd8() << 3));
    if (newborn) {
        flake.y = static_cast<int16_t>((2 + (Rnd8() % 16)) << 4);
    } else {
        flake.y = static_cast<int16_t>((12 + (Rnd8() % 160)) << 4);
    }
}

void DrawTree() {
    for (int i = 0; i < kTn; ++i) {
        const uint8_t kind = s_shape[i];
        if (kind == 1) {
            const int16_t tw = SinQ15(static_cast<uint16_t>(s_tick * 3 + s_tint[i] * 256));
            const int v = s_base_g[i] + (tw > 20000 ? 26 : 0);
            PlotCell(i % kTw, i / kTw, static_cast<uint8_t>(v * 3 / 10), static_cast<uint8_t>(v + 26), static_cast<uint8_t>(v / 4));
        } else if (kind == 2) {
            PlotCell(i % kTw, i / kTw, 0x4E, 0x34, 0x1C);
        }
    }

    for (const Bulb& bulb : s_bulbs) {
        const uint8_t phase = static_cast<uint8_t>(((s_tick >> 1) + bulb.ph) & 63);
        const int level = phase < 10 ? 255 : (phase < 14 ? 170 : 78);
        const int gain = level * kBrightness / 255;
        PlotCell(bulb.x, bulb.y, static_cast<uint8_t>(bulb.col[0] * gain / 255), static_cast<uint8_t>(bulb.col[1] * gain / 255),
                 static_cast<uint8_t>(bulb.col[2] * gain / 255));
    }

    const int sx = kTw / 2;
    const int sy = kTop - 3;
    const int16_t wave = SinQ15(s_breath);
    const int star = 36 + ((static_cast<int>(wave) + 32767) * 220 >> 16);
    for (int d = -2; d <= 2; ++d) {
        PlotCell(sx, sy + d, static_cast<uint8_t>(star), static_cast<uint8_t>(star * 3 / 4), static_cast<uint8_t>(star / 2));
        PlotCell(sx + d, sy, static_cast<uint8_t>(star), static_cast<uint8_t>(star * 3 / 4), static_cast<uint8_t>(star / 2));
        if (d != 0) {
            PlotCell(sx + d, sy + d, static_cast<uint8_t>(star * 3 / 4), static_cast<uint8_t>(star / 2), static_cast<uint8_t>(star / 3));
        }
    }
    PlotCell(sx, sy, static_cast<uint8_t>(star), static_cast<uint8_t>(star * 246 / 255), static_cast<uint8_t>(star * 210 / 255));

    for (Flake& flake : s_flakes) {
        flake.phase = static_cast<uint16_t>(flake.phase + flake.drift);
        flake.x = static_cast<int16_t>(flake.x + flake.vx);
        flake.y = static_cast<int16_t>(flake.y + flake.vy);
        if (flake.x < 0) {
            flake.x = 0;
        }
        if (flake.x >= (kScreenW << 4)) {
            flake.x = static_cast<int16_t>((kScreenW - 1) << 4);
        }
        const int py = flake.y >> 4;
        if (py >= 228) {
            PlaceFlake(flake, true);
            continue;
        }
        const int alpha = SnowAlpha(py);
        if (alpha < 8) {
            continue;
        }
        const int x = (flake.x + (SinQ15(flake.phase) >> 11)) >> 4;
        PlotFlake(x, py, alpha);
    }
}

}  // namespace

void tree_frame(float dt_sec) {
    (void)dt_sec;
    if (!EnsureBuf()) {
        return;
    }
    if (!s_ready) {
        InitTree();
        s_ready = true;
    }
    display_copy_bg(true);
    DrawTree();
    s_tick = static_cast<uint16_t>(s_tick + 3);
    s_breath = static_cast<uint16_t>(s_breath + 1480);
    display_flush_full();
}
