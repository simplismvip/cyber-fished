#include "flower_scene.hpp"

#include "assets.hpp"
#include "fx.hpp"
#include "wifi_time.hpp"

#include <nvs.h>

#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>

#include <atomic>
#include <ctime>

namespace {

constexpr const char* kTag = "flower";
constexpr int kHoldMs = 60000;

enum {
    kSpring = 0,
    kSummer = 1,
    kAutumn = 2,
    kWinter = 3,
};

enum {
    kClear = 0,
    kCloud = 1,
    kWind = 2,
    kWet = 3,
    kThunder = 4,
};

struct Pal {
    uint16_t stem;
    uint16_t leaf;
    uint16_t vein;
    uint16_t lo;
    uint16_t hi;
    uint16_t canopy;
    uint16_t canopy_hi;
    uint16_t trunk;
    uint16_t soil;
    uint8_t sky_r;
    uint8_t sky_g;
    uint8_t sky_b;
    uint8_t ground_r;
    uint8_t ground_g;
    uint8_t ground_b;
};

constexpr Pal kPal[4] = {
    {Rgb565(32, 124, 70), Rgb565(44, 150, 82), Rgb565(18, 96, 52), Rgb565(18, 100, 64), Rgb565(52, 170, 90),
     Rgb565(34, 92, 58), Rgb565(52, 118, 72), Rgb565(78, 56, 34), Rgb565(22, 64, 36), 18, 48, 28, 10, 28, 18},
    {Rgb565(40, 168, 78), Rgb565(72, 196, 96), Rgb565(24, 120, 60), Rgb565(30, 140, 72), Rgb565(96, 210, 110),
     Rgb565(40, 120, 68), Rgb565(80, 170, 90), Rgb565(78, 56, 34), Rgb565(20, 78, 40), 16, 56, 24, 8, 36, 16},
    {Rgb565(112, 96, 36), Rgb565(196, 148, 36), Rgb565(140, 88, 24), Rgb565(140, 100, 24), Rgb565(214, 164, 48),
     Rgb565(150, 96, 28), Rgb565(186, 128, 36), Rgb565(92, 60, 32), Rgb565(62, 40, 20), 36, 28, 16, 24, 16, 10},
    {Rgb565(118, 138, 132), Rgb565(168, 184, 176), Rgb565(96, 114, 110), Rgb565(124, 140, 134), Rgb565(196, 206, 200),
     Rgb565(132, 146, 150), Rgb565(210, 220, 224), Rgb565(92, 80, 70), Rgb565(168, 178, 184), 70, 78, 86, 48, 54, 60},
};

struct Tuft {
    int kind;
    int x;
    int phase;
    int speed;
    bool front;
};

constexpr Tuft kTufts[] = {
    {0, 0, 0, 130, false},   {0, 46, 57, 114, false}, {1, 24, 90, 90, false},
    {0, 156, 28, 122, false}, {1, 186, 73, 81, false}, {0, 206, 106, 138, false},
    {1, 96, 20, 98, true},   {0, 124, 81, 122, true},
};

constexpr uint32_t kDefaultInk = 0x00D62A30u;
constexpr uint16_t kCenter = Rgb565(255, 204, 46);
constexpr uint16_t kCore = Rgb565(255, 236, 150);
constexpr uint16_t kSun = Rgb565(255, 176, 48);
constexpr uint16_t kRay = Rgb565(255, 196, 80);
constexpr uint16_t kDimSun = Rgb565(220, 176, 78);
constexpr uint16_t kDimRay = Rgb565(210, 180, 110);

std::atomic<bool> s_ready{false};
std::atomic<uint8_t> s_mode{0};
std::atomic<uint8_t> s_season{0};
std::atomic<uint8_t> s_sky{0};
std::atomic<uint8_t> s_shown_season{0};
std::atomic<uint8_t> s_shown_sky{0};
std::atomic<uint32_t> s_ink{kDefaultInk};
std::atomic<int> s_need_roll{1};

int s_spin = 0;
int s_age_ms = 0;
int s_ms = 0;
bool s_slow = false;

int SkyCount(int season) { return season == kWinter ? 4 : 5; }

int Gust(int sky) {
    if (sky == kWind) {
        return 460;
    }
    if (sky == kWet || sky == kThunder) {
        return 294;
    }
    return 256;
}

int MonthSeason() {
    if (!time_valid()) {
        return kSpring;
    }
    const time_t now = time(nullptr);
    struct tm local = {};
    localtime_r(&now, &local);
    const int month = local.tm_mon + 1;
    if (month == 12 || month <= 2) {
        return kWinter;
    }
    if (month <= 5) {
        return kSpring;
    }
    if (month <= 8) {
        return kSummer;
    }
    return kAutumn;
}

void Remember() {
    nvs_handle_t handle = 0;
    if (nvs_open("flower", NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    nvs_set_u8(handle, "mode", s_mode.load());
    nvs_set_u8(handle, "season", s_season.load());
    nvs_set_u8(handle, "sky", s_sky.load());
    nvs_set_u32(handle, "ink", s_ink.load());
    nvs_commit(handle);
    nvs_close(handle);
}

void Ensure() {
    if (s_ready.load()) {
        return;
    }
    uint8_t mode = 0;
    uint8_t season = 0;
    uint8_t sky = 0;
    uint32_t ink = kDefaultInk;
    nvs_handle_t handle = 0;
    if (nvs_open("flower", NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u8(handle, "mode", &mode);
        nvs_get_u8(handle, "season", &season);
        nvs_get_u8(handle, "sky", &sky);
        nvs_get_u32(handle, "ink", &ink);
        nvs_close(handle);
    }
    if (season > kWinter) {
        season = 0;
    }
    if (sky > kThunder) {
        sky = 0;
    }
    s_mode.store(mode == 0 ? 0 : 1);
    s_season.store(season);
    s_sky.store(sky);
    s_ink.store(ink);
    s_ready.store(true);
}

uint16_t PetalColor(int variant) {
    const uint32_t ink = s_ink.load();
    int r = static_cast<int>((ink >> 16) & 0xFF);
    int g = static_cast<int>((ink >> 8) & 0xFF);
    int b = static_cast<int>(ink & 0xFF);
    const int num = variant == 1 ? 130 : (variant == 2 ? 68 : 100);
    r = r * num / 100;
    g = g * num / 100;
    b = b * num / 100;
    if (r > 255) {
        r = 255;
    }
    if (g > 255) {
        g = 255;
    }
    if (b > 255) {
        b = 255;
    }
    return Rgb565(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b));
}

int BendShift(int y, int root, int height, int phase, int amp) {
    if (amp == 0 || height <= 1) {
        return 0;
    }
    int from = root - y;
    if (from <= 0) {
        return 0;
    }
    if (from > height) {
        from = height;
    }
    const int bend = from * from * 256 / (height * height);
    const int lag = from * 18 / height;
    return Sin256(phase - lag) * amp * bend / (127 * 256);
}

void Span(int y, int x0, int x1, uint16_t color) {
    if (static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    if (x0 < 0) {
        x0 = 0;
    }
    if (x1 >= kScreenW) {
        x1 = kScreenW - 1;
    }
    if (x0 > x1) {
        return;
    }
    uint16_t* row = display_fb() + y * kScreenW;
    for (int x = x0; x <= x1; ++x) {
        row[x] = color;
    }
}

void EllSway(int cx, int cy, int rx, int ry, uint16_t color, int root, int height, int phase, int amp) {
    if (rx < 1) {
        rx = 1;
    }
    if (ry < 1) {
        ry = 1;
    }
    const int ry2 = ry * ry;
    for (int dy = -ry; dy <= ry; ++dy) {
        const int y = cy + dy;
        const int inner = ry2 - dy * dy;
        if (inner < 0) {
            continue;
        }
        const int span = rx * Isqrt(inner) / ry;
        const int shift = BendShift(y, root, height, phase, amp);
        Span(y, cx - span + shift, cx + span + shift, color);
    }
}

void RotSway(int cx, int cy, int rx, int ry, int ang, uint16_t color, int root, int height, int phase, int amp) {
    if (rx < 1) {
        rx = 1;
    }
    if (ry < 1) {
        ry = 1;
    }
    const int c = Cos256(ang);
    const int s = Sin256(ang);
    const int bound = (rx > ry ? rx : ry) + 2;
    const int rx2 = rx * rx;
    const int ry2 = ry * ry;
    const int lim = rx2 * ry2;
    for (int dy = -bound; dy <= bound; ++dy) {
        const int y = cy + dy;
        const int shift = BendShift(y, root, height, phase, amp);
        for (int dx = -bound; dx <= bound; ++dx) {
            const int lx = (dx * c + dy * s) / 127;
            const int ly = (-dx * s + dy * c) / 127;
            if (lx * lx * ry2 + ly * ly * rx2 <= lim) {
                Plot(cx + dx + shift, y, color);
            }
        }
    }
}

uint16_t Mix565(uint16_t a, uint16_t b, int part) {
    const int ar = (a >> 11) & 31;
    const int ag = (a >> 5) & 63;
    const int ab = a & 31;
    const int br = (b >> 11) & 31;
    const int bg = (b >> 5) & 63;
    const int bb = b & 31;
    const int inv = 256 - part;
    const int r = (ar * inv + br * part) >> 8;
    const int g = (ag * inv + bg * part) >> 8;
    const int bl = (ab * inv + bb * part) >> 8;
    return static_cast<uint16_t>((r << 11) | (g << 5) | bl);
}

uint16_t Recolor(uint16_t src, uint16_t lo, uint16_t hi) {
    const int r = (src >> 11) & 31;
    const int g = (src >> 5) & 63;
    const int b = src & 31;
    const int lum = (r * 2 + g + b) * 255 / (31 * 2 + 63 + 31);
    return Mix565(lo, hi, lum);
}

uint16_t Blend(uint16_t dst, uint16_t src, int alpha) {
    if (alpha >= 248) {
        return src;
    }
    const int w = (alpha + 4) >> 3;
    const int inv = 32 - w;
    const int dr = (dst >> 11) & 31;
    const int dg = (dst >> 5) & 63;
    const int db = dst & 31;
    const int sr = (src >> 11) & 31;
    const int sg = (src >> 5) & 63;
    const int sb = src & 31;
    const int r = (sr * w + dr * inv) >> 5;
    const int g = (sg * w + dg * inv) >> 5;
    const int b = (sb * w + db * inv) >> 5;
    return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

void BlitTuft(const Sprite* sprite, int dx, int dy, int phase, int amp, uint16_t lo, uint16_t hi) {
    if (sprite == nullptr || sprite->rgb == nullptr || sprite->alpha == nullptr) {
        return;
    }
    uint16_t* fb = display_fb();
    const int h = sprite->h;
    const int denom = h > 1 ? h - 1 : 1;
    for (int y = 0; y < h; ++y) {
        const int from_root = denom - y;
        const int bend = (from_root * from_root * 256) / (denom * denom);
        const int ang = (phase - (from_root * 36) / denom) & 255;
        const int shift = Sin256(ang) * amp * bend / (127 * 256);
        const int yy = dy + y;
        if (static_cast<unsigned>(yy) >= kScreenH) {
            continue;
        }
        uint16_t* row = fb + yy * kScreenW;
        for (int x = 0; x < sprite->w; ++x) {
            const int si = y * sprite->w + x;
            const int a = sprite->alpha[si];
            if (a < 8) {
                continue;
            }
            const int xx = dx + x + shift;
            if (static_cast<unsigned>(xx) >= kScreenW) {
                continue;
            }
            row[xx] = Blend(row[xx], Recolor(sprite->rgb[si], lo, hi), a);
        }
    }
}

int HillY(int x) {
    if (x < 120) {
        const int t = 120 - x;
        return 198 - 26 * t * t / (120 * 120);
    }
    return 198 + Sin256(x * 2) / 32;
}

void DrawSky(int season, int sky, bool flash) {
    uint8_t tr = 96;
    uint8_t tg = 150;
    uint8_t tb = 196;
    uint8_t br = 10;
    uint8_t bg = 18;
    uint8_t bb = 36;
    if (season == kWinter) {
        tr = 168;
        tg = 182;
        tb = 190;
        br = 46;
        bg = 58;
        bb = 72;
    } else if (season == kAutumn) {
        tr = 118;
        tg = 124;
        tb = 138;
        br = 28;
        bg = 30;
        bb = 42;
    } else if (season == kSummer && sky == kClear) {
        tr = 72;
        tg = 168;
        tb = 230;
        br = 12;
        bg = 48;
        bb = 96;
    } else if (sky == kCloud) {
        tr = 132;
        tg = 146;
        tb = 158;
        br = 36;
        bg = 44;
        bb = 56;
    } else if (sky == kWet || sky == kThunder) {
        tr = 64;
        tg = 78;
        tb = 96;
        br = 16;
        bg = 20;
        bb = 30;
    } else if (sky == kWind) {
        tr = 120;
        tg = 156;
        tb = 186;
        br = 22;
        bg = 34;
        bb = 52;
    }
    if (flash) {
        tr = static_cast<uint8_t>(tr + 140 > 255 ? 255 : tr + 140);
        tg = static_cast<uint8_t>(tg + 140 > 255 ? 255 : tg + 140);
        tb = static_cast<uint8_t>(tb + 140 > 255 ? 255 : tb + 140);
        br = static_cast<uint8_t>(br + 80 > 255 ? 255 : br + 80);
        bg = static_cast<uint8_t>(bg + 80 > 255 ? 255 : bg + 80);
        bb = static_cast<uint8_t>(bb + 80 > 255 ? 255 : bb + 80);
    }
    uint16_t* fb = display_fb();
    for (int y = 0; y < kScreenH; ++y) {
        const int r = tr + (br - tr) * y / (kScreenH - 1);
        const int g = tg + (bg - tg) * y / (kScreenH - 1);
        const int b = tb + (bb - tb) * y / (kScreenH - 1);
        const uint16_t color = Rgb565(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b));
        uint16_t* row = fb + y * kScreenW;
        for (int x = 0; x < kScreenW; ++x) {
            row[x] = color;
        }
    }
}

void DrawSun(int spin, bool bright, int body) {
    constexpr int kCx = 176;
    constexpr int kCy = 40;
    const uint16_t ray = bright ? kRay : kDimRay;
    const uint16_t core = bright ? kSun : kDimSun;
    for (int i = 0; i < 8; ++i) {
        const int ang = spin + i * 32;
        const int c = Cos256(ang);
        const int s = Sin256(ang);
        const int x0 = kCx + c * (body + 2) / 127;
        const int y0 = kCy + s * (body + 2) / 127;
        const int x1 = kCx + c * (body + 10) / 127;
        const int y1 = kCy + s * (body + 10) / 127;
        for (int step = 0; step <= 10; ++step) {
            Plot(x0 + (x1 - x0) * step / 10, y0 + (y1 - y0) * step / 10, ray);
        }
    }
    EllSway(kCx, kCy, body, body, core, kCy, 1, 0, 0);
}

void DrawClouds(int sky, int shift) {
    const uint16_t color = (sky == kWet || sky == kThunder) ? Rgb565(88, 100, 116)
                           : sky == kWind                   ? Rgb565(158, 170, 182)
                                                            : Rgb565(186, 198, 208);
    const int speed = sky == kWind ? 3 : 1;
    const int blob[3][4] = {{36, 36, 28, 10}, {108, 28, 36, 12}, {186, 40, 26, 9}};
    for (int i = 0; i < 3; ++i) {
        int x = blob[i][0] + shift * speed + i * 20;
        x = (x % 300 + 300) % 300 - 30;
        FillEll(x, blob[i][1], blob[i][2], blob[i][3], color, 0);
    }
}

void DrawGround(int season) {
    const uint16_t soil = kPal[season].soil;
    uint16_t* fb = display_fb();
    for (int x = 0; x < kScreenW; ++x) {
        const int y0 = HillY(x);
        for (int y = y0; y < kScreenH; ++y) {
            fb[y * kScreenW + x] = soil;
        }
    }
}

void DrawTree(int season, int phase, int amp) {
    const Pal& pal = kPal[season];
    constexpr int kW = 84;
    constexpr int kH = 96;
    const int x = 8;
    const int y = HillY(28) - kH + 6;
    const int cx = x + kW * 48 / 100;
    const int root = y + kH - 1;
    if (season == kWinter) {
        EllSway(cx, y + kH * 72 / 100, 2, kH * 30 / 100, pal.trunk, root, kH, phase, amp);
        const int limb[5][3] = {{-2, 46, 175}, {2, 38, 210}, {0, 32, 188}, {-8, 40, 160}, {7, 44, 220}};
        for (const auto& arm : limb) {
            RotSway(cx + arm[0], y + kH * arm[1] / 100, 14, 2, arm[2], pal.trunk, root, kH, phase, amp);
            RotSway(cx + arm[0] - 2, y + kH * arm[1] / 100 - 3, 2, 2, arm[2], Rgb565(236, 242, 246), root, kH, phase, amp);
        }
        return;
    }
    EllSway(cx, y + kH * 36 / 100, kW * 30 / 100, kH * 24 / 100, pal.canopy, root, kH, phase, amp);
    EllSway(cx - kW * 14 / 100, y + kH * 46 / 100, kW * 20 / 100, kH * 16 / 100, pal.canopy, root, kH, phase, amp);
    EllSway(cx + kW * 12 / 100, y + kH * 44 / 100, kW * 18 / 100, kH * 15 / 100, pal.canopy_hi, root, kH, phase, amp);
    EllSway(cx, y + kH * 28 / 100, kW * 16 / 100, kH * 14 / 100, pal.canopy_hi, root, kH, phase, amp);
    EllSway(cx, y + kH * 78 / 100, kW * 45 / 1000 + 2, kH * 22 / 100, pal.trunk, root, kH, phase, amp);
}

void DrawFlower(int left, int top, int box_w, int box_h, int phase, int amp, const Pal& pal, bool far) {
    const int root = top + box_h - 1;
    const int cx = left + box_w / 2;
    const int head = top + box_h * 30 / 100;
    auto scale = [box_h](int v) { return v * box_h / 132; };
    auto ink = [&](uint16_t color) { return far ? Mix565(color, Rgb565(150, 164, 174), 46) : color; };
    const uint16_t stem = ink(pal.stem);
    const uint16_t leaf = ink(pal.leaf);
    const uint16_t vein = ink(pal.vein);
    int stem_rx = scale(2);
    if (stem_rx < 1) {
        stem_rx = 1;
    }
    EllSway(cx, top + box_h * 66 / 100, stem_rx, box_h * 36 / 100, stem, root, box_h, phase, amp);
    const int leaves[2][3] = {{-9, 58, 175}, {10, 62, 210}};
    for (const auto& item : leaves) {
        int lrx = scale(18);
        int lry = scale(4);
        if (lrx < 6) {
            lrx = 6;
        }
        if (lry < 2) {
            lry = 2;
        }
        const int lx = cx + scale(item[0]);
        const int ly = top + box_h * item[1] / 100;
        RotSway(lx, ly, lrx, lry, item[2], leaf, root, box_h, phase, amp);
        RotSway(lx, ly, lrx * 7 / 10, 1, item[2], vein, root, box_h, phase, amp);
    }
    for (int i = 0; i < 5; ++i) {
        const int ang = 192 + i * 256 / 5;
        int length = scale(15 + (i % 2) * 3);
        if (length < 6) {
            length = 6;
        }
        const int px = cx + Cos256(ang) * length * 62 / 100 / 127;
        const int py = head + Sin256(ang) * length * 62 / 100 / 127;
        int ry = scale(6);
        if (ry < 3) {
            ry = 3;
        }
        RotSway(px, py, length * 58 / 100, ry, ang, ink(PetalColor(i % 3)), root, box_h, phase, amp);
    }
    int center = scale(6);
    if (center < 3) {
        center = 3;
    }
    EllSway(cx, head, center, center - 1, ink(kCenter), root, box_h, phase, amp);
    EllSway(cx - 1, head - 1, 2, 2, ink(kCore), root, box_h, phase, amp);
}

void DrawTufts(int season, bool front, int gust) {
    const Pal& pal = kPal[season];
    for (const Tuft& tuft : kTufts) {
        if (tuft.front != front) {
            continue;
        }
        const Sprite* sprite = assets_sprite(tuft.kind == 0 ? kSpPlantA : kSpPlantB);
        if (sprite == nullptr) {
            continue;
        }
        const int amp = (tuft.kind == 0 ? 14 : 8) * gust / 256;
        const int phase = (tuft.phase + s_ms * tuft.speed / 1000) & 255;
        const int y = kScreenH - sprite->h + (front ? 8 : 4);
        BlitTuft(sprite, tuft.x, y, phase, amp, pal.lo, pal.hi);
    }
}

void DrawRain(int tick, bool hard) {
    const int slant = hard ? 8 : 2;
    const uint16_t color = Rgb565(186, 206, 220);
    for (int i = 0; i < 36; ++i) {
        int x = (i * 29 + tick * (4 + slant)) % (kScreenW + 24) - 12;
        int y = (i * 47 + tick * 14) % (kScreenH + 20) - 10;
        for (int s = 0; s < 8; ++s) {
            Plot(x + s * slant / 5, y + s, color);
        }
    }
}

void DrawSnow(int tick) {
    const uint16_t color = Rgb565(240, 246, 250);
    for (int i = 0; i < 28; ++i) {
        const int drift = Sin256(tick * 2 + i * 9) / 16;
        const int x = (i * 37 + tick + drift) % kScreenW;
        const int y = (i * 23 + tick * 2) % kScreenH;
        const int r = i % 5 == 0 ? 2 : 1;
        FillEll(x, y, r, r, color, 0);
    }
}

void DrawBolt() {
    int x = 198;
    int y = 26;
    int prev_x = x;
    int prev_y = y;
    for (int i = 0; i < 5; ++i) {
        x += (i % 2 == 0) ? -14 : 12;
        y += 12;
        const int n = (x > prev_x ? x - prev_x : prev_x - x) > (y - prev_y) ? (x > prev_x ? x - prev_x : prev_x - x)
                                                                             : (y - prev_y);
        for (int s = 0; s <= n; ++s) {
            Plot(prev_x + (x - prev_x) * s / n, prev_y + (y - prev_y) * s / n, Rgb565(248, 250, 255));
        }
        prev_x = x;
        prev_y = y;
    }
}

void Resolve(int dt_ms, int& season, int& sky, int& gust) {
    const bool manual = s_mode.load() != 0;
    season = manual ? s_season.load() : MonthSeason();
    if (season > kWinter) {
        season = kSpring;
    }
    const int count = SkyCount(season);
    if (!manual) {
        if (s_need_roll.exchange(0) != 0) {
            s_spin = static_cast<int>(esp_random() % static_cast<uint32_t>(count));
            s_age_ms = 0;
        }
        s_age_ms += dt_ms;
        if (s_age_ms >= kHoldMs) {
            s_age_ms -= kHoldMs;
            s_spin = (s_spin + 1) % count;
        }
        if (s_spin >= count) {
            s_spin = 0;
        }
        sky = s_spin;
    } else {
        sky = s_sky.load();
        if (sky >= count) {
            sky = count - 1;
        }
    }
    if (season == kWinter && sky == kWet) {
        gust = 128;
    } else {
        gust = Gust(sky);
    }
    s_shown_season.store(static_cast<uint8_t>(season));
    s_shown_sky.store(static_cast<uint8_t>(sky));
}

}  // namespace

void flower_apply(int mode, int season, int sky) {
    Ensure();
    if (mode == 0) {
        s_mode.store(0);
        s_need_roll.store(1);
        Remember();
        return;
    }
    if (season < 0) {
        season = 0;
    }
    if (season > kWinter) {
        season = kWinter;
    }
    const int count = SkyCount(season);
    if (sky < 0) {
        sky = 0;
    }
    if (sky >= count) {
        sky = count - 1;
    }
    s_season.store(static_cast<uint8_t>(season));
    s_sky.store(static_cast<uint8_t>(sky));
    s_mode.store(1);
    Remember();
}

void flower_ink_apply(uint8_t r, uint8_t g, uint8_t b) {
    Ensure();
    const uint32_t ink = (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
    s_ink.store(ink);
    Remember();
}

void flower_ink(uint8_t* r, uint8_t* g, uint8_t* b) {
    Ensure();
    const uint32_t ink = s_ink.load();
    if (r != nullptr) {
        *r = static_cast<uint8_t>((ink >> 16) & 0xFF);
    }
    if (g != nullptr) {
        *g = static_cast<uint8_t>((ink >> 8) & 0xFF);
    }
    if (b != nullptr) {
        *b = static_cast<uint8_t>(ink & 0xFF);
    }
}

void flower_status(int* mode, int* season, int* sky) {
    Ensure();
    if (mode != nullptr) {
        *mode = s_mode.load();
    }
    if (season != nullptr) {
        *season = s_shown_season.load();
    }
    if (sky != nullptr) {
        *sky = s_shown_sky.load();
    }
}

void flower_frame(float dt_sec) {
    Ensure();
    if (dt_sec < 0.0f) {
        dt_sec = 0.0f;
    }
    if (dt_sec > 0.1f) {
        dt_sec = 0.1f;
    }
    const int dt_ms = static_cast<int>(dt_sec * 1000.0f);
    s_ms += dt_ms;
    int season = 0;
    int sky = 0;
    int gust = 256;
    Resolve(dt_ms, season, sky, gust);
    const bool flash = sky == kThunder && ((s_ms / 80) % 8) < 2;
    const int64_t t0 = esp_timer_get_time();
    DrawSky(season, sky, flash);
    if (sky == kClear) {
        DrawSun(s_ms / 80, true, season == kSummer ? 12 : 10);
    } else if (sky == kCloud) {
        DrawClouds(sky, s_ms / 140);
        DrawSun(s_ms / 80, false, 9);
    } else if (sky == kWind) {
        DrawClouds(sky, s_ms / 40);
    } else if (sky == kWet || sky == kThunder) {
        DrawClouds(sky, s_ms / 200);
    }
    DrawGround(season);
    const Pal& pal = kPal[season];
    DrawTree(season, (s_ms * 40 / 1000) & 255, 3 * gust / 256);
    const int far_x = 176;
    const int far_h = 72;
    const int far_y = HillY(far_x + 27) - far_h + 24;
    DrawFlower(far_x, far_y, 54, far_h, (s_ms * 90 / 1000) & 255, 5 * gust / 256, pal, true);
    DrawTufts(season, false, gust);
    DrawFlower(72, kScreenH - 112 + 2, 84, 112, (s_ms * 106 / 1000) & 255, 11 * gust / 256, pal, false);
    DrawTufts(season, true, gust);
    const int tick = s_ms / 50;
    if (sky == kThunder || (sky == kWet && season != kWinter)) {
        DrawRain(tick, sky == kThunder);
    } else if (sky == kWet && season == kWinter) {
        DrawSnow(tick);
    }
    if (flash) {
        DrawBolt();
    }
    const int64_t us = esp_timer_get_time() - t0;
    if (us > 45000 && !s_slow) {
        ESP_LOGW(kTag, "一帧 %lld us", static_cast<long long>(us));
        s_slow = true;
    }
    display_flush_full();
}
