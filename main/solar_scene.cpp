#include "solar_scene.hpp"

#include "display.hpp"

#include <cmath>

namespace {

constexpr int kPlanets = 8;
constexpr int kCx = 120;
constexpr int kCy = 120;
constexpr float kDaysPerSec = 30.0f;

constexpr int16_t kSinQ15[256] = {
    0,     804,   1608,   2410,   3212,   4011,   4808,   5602,  6393,  7179,  7962,  8739,  9512,  10278, 11039, 11793,
    12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530, 18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
    23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790, 27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
    30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971, 32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757,
    32767, 32757, 32728, 32678, 32609, 32521, 32412, 32285, 32137, 31971, 31785, 31580, 31356, 31113, 30852, 30571,
    30273, 29956, 29621, 29268, 28898, 28510, 28105, 27683, 27245, 26790, 26319, 25832, 25329, 24811, 24279, 23731,
    23170, 22594, 22005, 21403, 20787, 20159, 19519, 18868, 18204, 17530, 16846, 16151, 15446, 14732, 14010, 13279,
    12539, 11793, 11039, 10278, 9512,  8739,  7962,  7179,  6393,  5602,  4808,  4011,  3212,  2410,  1608,  804,
    0,     -804,  -1608,  -2410,  -3212,  -4011,  -4808,  -5602, -6393, -7179, -7962, -8739, -9512, -10278, -11039, -11793,
    -12539, -13279, -14010, -14732, -15446, -16151, -16846, -17530, -18204, -18868, -19519, -20159, -20787, -21403, -22005, -22594,
    -23170, -23731, -24279, -24811, -25329, -25832, -26319, -26790, -27245, -27683, -28105, -28510, -28898, -29268, -29621, -29956,
    -30273, -30571, -30852, -31113, -31356, -31580, -31785, -31971, -32137, -32285, -32412, -32521, -32609, -32678, -32728, -32757,
    -32767, -32757, -32728, -32678, -32609, -32521, -32412, -32285, -32137, -31971, -31785, -31580, -31356, -31113, -30852, -30571,
    -30273, -29956, -29621, -29268, -28898, -28510, -28105, -27683, -27245, -26790, -26319, -25832, -25329, -24811, -24279, -23731,
    -23170, -22594, -22005, -21403, -20787, -20159, -19519, -18868, -18204, -17530, -16846, -16151, -15446, -14732, -14010, -13279,
    -12539, -11793, -11039, -10278, -9512, -8739, -7962, -7179, -6393, -5602, -4808, -4011, -3212, -2410, -1608, -804,
};

struct Planet {
    uint16_t period_days;
    int16_t e_q15;
    int16_t au_milli;
    int16_t a_px;
    int16_t b_px;
    int16_t focus;
    uint32_t phase_q8;
    uint32_t inc_q8;
    uint8_t color[3];
    uint8_t radius;
};

Planet s_planets[kPlanets] = {
    {88, 6737, 387, 0, 0, 0, 0, 0, {185, 179, 168}, 1},
    {225, 223, 723, 0, 0, 0, 0, 0, {240, 217, 168}, 2},
    {365, 547, 1000, 0, 0, 0, 0, 0, {121, 184, 229}, 2},
    {687, 3060, 1524, 0, 0, 0, 0, 0, {209, 105, 63}, 2},
    {4333, 1602, 5203, 0, 0, 0, 0, 0, {216, 168, 106}, 4},
    {10759, 1857, 9537, 0, 0, 0, 0, 0, {224, 200, 138}, 3},
    {30688, 1546, 19190, 0, 0, 0, 0, 0, {143, 211, 220}, 3},
    {60190, 281, 30070, 0, 0, 0, 0, 0, {111, 141, 214}, 3},
};

constexpr uint16_t kStart[kPlanets] = {4000, 28000, 12000, 42000, 54000, 7000, 33000, 47000};

bool s_ready = false;

int16_t SinQ15(uint16_t angle) {
    return kSinQ15[static_cast<uint8_t>(angle >> 8)];
}

int16_t CosQ15(uint16_t angle) {
    return kSinQ15[static_cast<uint8_t>((angle + 16384) >> 8)];
}

int32_t MulPx(int16_t px, int16_t q15) {
    return (static_cast<int32_t>(px) * q15) >> 15;
}

int32_t MulQ15(int32_t a, int16_t b) {
    return (a * b) >> 15;
}

uint16_t KeplerSolve(uint16_t mean, int16_t e_q15) {
    int32_t eccentric = mean;
    for (int i = 0; i < 3; ++i) {
        eccentric = static_cast<int32_t>(mean) + MulQ15(e_q15, SinQ15(static_cast<uint16_t>(eccentric)));
    }
    return static_cast<uint16_t>(eccentric);
}

void SolarInit() {
    for (int i = 0; i < kPlanets; ++i) {
        Planet* planet = &s_planets[i];
        const float au = planet->au_milli / 1000.0f;
        const float e = planet->e_q15 / 32767.0f;
        const float axis = 18.0f + 12.0f * (std::pow(au, 0.55f) - 0.5f);
        planet->a_px = static_cast<int16_t>(axis + 0.5f);
        planet->b_px = static_cast<int16_t>(axis * std::sqrt(1.0f - e * e) + 0.5f);
        planet->focus = static_cast<int16_t>(-axis * e);
        planet->phase_q8 = static_cast<uint32_t>(kStart[i]) << 8;
        planet->inc_q8 = static_cast<uint32_t>(65536.0 * 256.0 / planet->period_days);
    }
    s_ready = true;
}

void SolarStep(uint32_t milli_days) {
    for (int i = 0; i < kPlanets; ++i) {
        s_planets[i].phase_q8 += static_cast<uint32_t>((static_cast<uint64_t>(s_planets[i].inc_q8) * milli_days) / 1000);
    }
}

void SolarPos(int index, int16_t* x, int16_t* y) {
    const Planet* planet = &s_planets[index];
    const uint16_t mean = static_cast<uint16_t>(planet->phase_q8 >> 8);
    const uint16_t eccentric = KeplerSolve(mean, planet->e_q15);
    *x = static_cast<int16_t>(MulPx(planet->a_px, CosQ15(eccentric)) + planet->focus);
    *y = static_cast<int16_t>(MulPx(planet->b_px, SinQ15(eccentric)));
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

void DrawOrbit(const Planet& planet) {
    const uint16_t color = Rgb565(static_cast<uint8_t>(planet.color[0] / 5 + 36), static_cast<uint8_t>(planet.color[1] / 5 + 32),
                                  static_cast<uint8_t>(planet.color[2] / 5 + 28));
    for (int step = 0; step < 512; ++step) {
        const uint16_t angle = static_cast<uint16_t>(step * 128);
        const int x = kCx + static_cast<int>(MulPx(planet.a_px, CosQ15(angle)) + planet.focus);
        const int y = kCy + static_cast<int>(MulPx(planet.b_px, SinQ15(angle)));
        Plot(x, y, color);
    }
}

struct Star {
    uint8_t x;
    uint8_t y;
    uint8_t phase;
    uint8_t tint;
};

constexpr Star kStars[] = {
    {18, 20, 0, 0},    {48, 14, 53, 1},   {86, 26, 106, 0},  {164, 16, 159, 2}, {206, 22, 212, 0}, {228, 18, 9, 1},
    {12, 54, 62, 0},   {24, 98, 115, 2},  {14, 146, 168, 0}, {20, 198, 221, 1}, {16, 228, 18, 0},  {232, 58, 71, 2},
    {224, 108, 124, 0},{230, 162, 177, 1},{218, 206, 230, 0},{226, 232, 27, 2}, {58, 228, 80, 0},  {112, 222, 133, 1},
    {168, 230, 186, 0},{204, 216, 239, 2},{40, 168, 36, 1},  {72, 188, 89, 0},  {36, 124, 142, 2}, {196, 46, 195, 0},
    {168, 68, 248, 1}, {208, 92, 45, 0},  {184, 136, 98, 2}, {214, 154, 151, 0},{92, 44, 204, 1},  {60, 70, 1, 0},
    {34, 42, 54, 2},   {150, 204, 107, 0},{128, 210, 160, 1},{86, 206, 213, 0}, {102, 92, 10, 2},  {146, 84, 63, 0},
    {94, 154, 116, 1}, {156, 158, 169, 0},{68, 116, 222, 2}, {174, 114, 19, 0}, {118, 64, 72, 1},  {122, 184, 125, 0},
    {48, 148, 178, 2}, {190, 188, 231, 0},{158, 38, 28, 1},  {188, 72, 81, 0},
};

uint16_t s_twinkle = 0;
uint16_t s_sun_breath = 0;

void DrawStars() {
    for (const Star& star : kStars) {
        const int wave = SinQ15(static_cast<uint16_t>(s_twinkle + (static_cast<uint16_t>(star.phase) << 8)));
        const int u = (wave + 32768) >> 8;
        int bri = 32 + (u * u) / 260;
        if (bri > 255) {
            bri = 255;
        }
        uint8_t r = static_cast<uint8_t>(bri);
        uint8_t g = static_cast<uint8_t>(bri);
        uint8_t b = static_cast<uint8_t>(bri * 15 / 16);
        if (star.tint == 1) {
            r = static_cast<uint8_t>(bri * 3 / 5);
            g = static_cast<uint8_t>(bri * 5 / 6);
            b = static_cast<uint8_t>(bri);
        } else if (star.tint == 2) {
            r = static_cast<uint8_t>(bri);
            g = static_cast<uint8_t>(bri * 5 / 6);
            b = static_cast<uint8_t>(bri * 2 / 5);
        }
        Plot(star.x, star.y, Rgb565(r, g, b));
        if (u > 175) {
            const uint16_t glow = Rgb565(static_cast<uint8_t>(r / 3), static_cast<uint8_t>(g / 3), static_cast<uint8_t>(b / 3));
            Plot(star.x - 1, star.y, glow);
            Plot(star.x + 1, star.y, glow);
            Plot(star.x, star.y - 1, glow);
            Plot(star.x, star.y + 1, glow);
        }
    }
}

void DrawSaturnRing(int cx, int cy) {
    const uint16_t color = Rgb565(210, 188, 130);
    for (int step = 0; step < 96; ++step) {
        const uint16_t angle = static_cast<uint16_t>(step * 682);
        Plot(cx + static_cast<int>(MulPx(8, CosQ15(angle))), cy + static_cast<int>(MulPx(3, SinQ15(angle))), color);
    }
}

void AddRgb(int x, int y, int r, int g, int b) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    uint16_t* pixel = display_fb() + y * kScreenW + x;
    const uint16_t dst = *pixel;
    int dr = ((dst >> 11) & 31) << 3;
    int dg = ((dst >> 5) & 63) << 2;
    int db = (dst & 31) << 3;
    dr += r;
    dg += g;
    db += b;
    if (dr > 255) {
        dr = 255;
    }
    if (dg > 255) {
        dg = 255;
    }
    if (db > 255) {
        db = 255;
    }
    *pixel = Rgb565(static_cast<uint8_t>(dr), static_cast<uint8_t>(dg), static_cast<uint8_t>(db));
}

void DrawSun() {
    const int wave = SinQ15(s_sun_breath);
    const int u = (wave + 32768) >> 8;
    const int core = 7 + u * 3 / 255;
    const int halo = 14 + u * 10 / 255;
    const int strength = 80 + u * 175 / 255;
    const int halo2 = halo * halo;
    const int core2 = core * core;
    const int span = halo2 - core2;
    for (int dy = -halo; dy <= halo; ++dy) {
        for (int dx = -halo; dx <= halo; ++dx) {
            const int d2 = dx * dx + dy * dy;
            if (d2 > halo2 || d2 <= core2) {
                continue;
            }
            const int t = (halo2 - d2) * 255 / span;
            const int k = t * strength / 255;
            if (k < 12) {
                continue;
            }
            AddRgb(kCx + dx, kCy + dy, k, k * 148 / 255, k * 28 / 255);
        }
    }
    FillDisc(kCx, kCy, core, Rgb565(255, static_cast<uint8_t>(96 + u * 70 / 255), static_cast<uint8_t>(16 + u * 24 / 255)));
    FillDisc(kCx, kCy, core - 3, Rgb565(255, static_cast<uint8_t>(168 + u * 50 / 255), static_cast<uint8_t>(36 + u * 48 / 255)));
    FillDisc(kCx, kCy, 2 + u / 160, Rgb565(255, static_cast<uint8_t>(228 + u * 24 / 255), static_cast<uint8_t>(180 + u * 50 / 255)));
}

void DrawSolar() {
    DrawStars();
    for (int i = 0; i < kPlanets; ++i) {
        DrawOrbit(s_planets[i]);
    }
    DrawSun();
    for (int i = 0; i < kPlanets; ++i) {
        int16_t dx = 0;
        int16_t dy = 0;
        SolarPos(i, &dx, &dy);
        const int x = kCx + dx;
        const int y = kCy + dy;
        if (i == 5) {
            DrawSaturnRing(x, y);
        }
        const Planet& planet = s_planets[i];
        FillDisc(x, y, planet.radius, Rgb565(planet.color[0], planet.color[1], planet.color[2]));
    }
}

}  // namespace

void solar_frame(float dt_sec) {
    if (!s_ready) {
        SolarInit();
    }
    if (dt_sec > 0.1f) {
        dt_sec = 0.1f;
    }
    if (dt_sec < 0) {
        dt_sec = 0;
    }
    SolarStep(static_cast<uint32_t>(dt_sec * kDaysPerSec * 1000.0f));
    s_twinkle = static_cast<uint16_t>(s_twinkle + static_cast<uint16_t>(dt_sec * 36000.0f));
    s_sun_breath = static_cast<uint16_t>(s_sun_breath + static_cast<uint16_t>(dt_sec * 18000.0f));
    display_copy_bg(true);
    DrawSolar();
    display_flush_full();
}
