#include "bars_scene.hpp"

#include "assets.hpp"
#include "display.hpp"
#include "fx.hpp"
#include "mic.hpp"

#include <nvs.h>

#include <atomic>
#include <cmath>
#include <cstdio>

namespace {

constexpr int kN = 120;

struct Pt {
    int16_t x;
    int16_t y;
};

Pt s_hist[3][kN];
int s_hist_n = 0;
int s_slot = 0;
float s_time = 0;
constexpr uint32_t kDefaultInk = 0x005ADCFFu;
std::atomic<uint32_t> s_ink{kDefaultInk};
std::atomic<bool> s_ready{false};
int s_db_shown = -1;
float s_db_age = 0;

struct Ink {
    int r;
    int g;
    int b;
};

Ink Unpack(uint32_t ink) {
    return {static_cast<int>((ink >> 16) & 0xFF), static_cast<int>((ink >> 8) & 0xFF), static_cast<int>(ink & 0xFF)};
}

Ink Mix(Ink c, int toward, int amt) {
    return {(c.r * (255 - amt) + toward * amt) / 255, (c.g * (255 - amt) + toward * amt) / 255,
            (c.b * (255 - amt) + toward * amt) / 255};
}

Ink Scale(Ink c, int num, int den) {
    return {c.r * num / den, c.g * num / den, c.b * num / den};
}

void Shades(Ink* glow, Ink* old, Ink* mid, Ink* main, Ink* core, Ink* hot) {
    const uint32_t ink = s_ink.load();
    if (ink == kDefaultInk) {
        *glow = {24, 70, 130};
        *old = {24, 70, 110};
        *mid = {50, 150, 210};
        *main = {90, 220, 255};
        *core = {235, 255, 255};
        *hot = {180, 245, 255};
        return;
    }
    const Ink c = Unpack(ink);
    *main = c;
    *core = Mix(c, 255, 210);
    *hot = Mix(c, 255, 140);
    *mid = Scale(c, 7, 10);
    *old = Scale(c, 35, 100);
    *glow = Scale(c, 4, 10);
}

void Remember(uint32_t ink) {
    nvs_handle_t handle = 0;
    if (nvs_open("bars", NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    nvs_set_u32(handle, "ink", ink);
    nvs_commit(handle);
    nvs_close(handle);
}

void Ensure() {
    if (s_ready.load()) {
        return;
    }
    uint32_t ink = kDefaultInk;
    nvs_handle_t handle = 0;
    if (nvs_open("bars", NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u32(handle, "ink", &ink);
        nvs_close(handle);
    }
    s_ink.store(ink);
    s_ready.store(true);
}

int Isqrt(int n) {
    if (n <= 0) {
        return 0;
    }
    int x = n;
    int y = (x + 1) >> 1;
    while (y < x) {
        x = y;
        y = (x + n / x) >> 1;
    }
    return x;
}

float Kick(float t) {
    const float phase = std::fmod(t * 2.05f, 1.0f);
    const float down = std::exp(-phase * 7.0f);
    const float off_phase = std::fmod(phase + 0.5f, 1.0f);
    const float off = std::exp(-off_phase * 10.0f) * 0.35f;
    const float k = down + off;
    return k > 1.0f ? 1.0f : k;
}

void PointAt(Pt* pt, int ang, int sample) {
    const int radius = 82 + sample * 22 / 127;
    pt->x = static_cast<int16_t>(120 + Cos256(ang) * radius / 127);
    pt->y = static_cast<int16_t>(120 + Sin256(ang) * radius / 127);
}

void BuildSynthetic(float t, int beat, Pt* pts) {
    const int spin = static_cast<int>(t * 22.4f);
    const int tb = static_cast<int>(t * 130.4f);
    const int tm = static_cast<int>(t * 346.0f);
    const int th = static_cast<int>(t * 692.0f);
    const int env_b = 64 + beat * 192 / 255;
    const int env_m = 90 + beat * 166 / 255;
    const int env_h = 51 + beat * 128 / 255;
    for (int i = 0; i < kN; ++i) {
        const int ang = i * 256 / kN + spin;
        int sample = Sin256(ang * 3 + tb) * env_b / 256 * 108 / 256;
        sample += Sin256(ang * 9 - tm) * env_m / 256 * 92 / 256;
        sample += Sin256(ang * 21 + th) * env_h / 256 * 56 / 256;
        PointAt(&pts[i], ang, sample);
    }
}

void BuildLive(Pt* pts) {
    int16_t wave[kN];
    mic_wave(wave, kN);
    for (int i = 0; i < kN; ++i) {
        PointAt(&pts[i], i * 256 / kN, wave[i]);
    }
}

void DrawGlow(int radius, int cr, int cg, int cb, bool soft) {
    if (radius < 2) {
        return;
    }
    const int r2 = radius * radius;
    for (int y = -radius; y <= radius; ++y) {
        const int xspan = Isqrt(r2 - y * y);
        for (int x = -xspan; x <= xspan; ++x) {
            const int dist = Isqrt(x * x + y * y);
            int u = (radius - dist) * 255 / radius;
            if (u < 0) {
                u = 0;
            }
            const int uu = u * u / 255;
            const int k = soft ? (u + uu) / 2 : uu;
            if (k <= 0) {
                continue;
            }
            AddPlot(120 + x, 120 + y, Rgb565(static_cast<uint8_t>(cr * k / 255), static_cast<uint8_t>(cg * k / 255),
                                             static_cast<uint8_t>(cb * k / 255)));
        }
    }
}

void KeepBright(int x, int y, uint16_t src) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    uint16_t* p = display_fb() + y * kScreenW + x;
    const uint16_t dst = *p;
    const int r = ((dst >> 11) & 31) > ((src >> 11) & 31) ? ((dst >> 11) & 31) : ((src >> 11) & 31);
    const int g = ((dst >> 5) & 63) > ((src >> 5) & 63) ? ((dst >> 5) & 63) : ((src >> 5) & 63);
    const int b = (dst & 31) > (src & 31) ? (dst & 31) : (src & 31);
    *p = static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

void DrawSoftLine(int x0, int y0, int x1, int y1, Ink color, int width) {
    const int dx = x1 - x0;
    const int dy = y1 - y0;
    const int adx = dx < 0 ? -dx : dx;
    const int ady = dy < 0 ? -dy : dy;
    int len = adx > ady ? adx : ady;
    if (len < 1) {
        len = 1;
    }
    const int sx = dx * 256 / len;
    const int sy = dy * 256 / len;
    const int px = -dy * 256 / len;
    const int py = dx * 256 / len;
    int x = x0 << 8;
    int y = y0 << 8;
    const int span = width * width;
    for (int i = 0; i <= len; ++i) {
        const int bx = x >> 8;
        const int by = y >> 8;
        for (int w = -width; w <= width; ++w) {
            const int aw = w < 0 ? -w : w;
            const int edge = width - aw;
            const int k = edge * edge * 255 / span;
            if (k < 8) {
                continue;
            }
            KeepBright(bx + ((px * w) >> 8), by + ((py * w) >> 8),
                       Rgb565(static_cast<uint8_t>(color.r * k / 255), static_cast<uint8_t>(color.g * k / 255),
                              static_cast<uint8_t>(color.b * k / 255)));
        }
        x += sx;
        y += sy;
    }
}

void DrawRing(const Pt* pts, Ink color, int width) {
    for (int i = 0; i < kN; ++i) {
        const Pt& a = pts[i];
        const Pt& b = pts[(i + 1) % kN];
        DrawSoftLine(a.x, a.y, b.x, b.y, color, width);
    }
}

void StepDb(float dt_sec) {
    s_db_age += dt_sec;
    if (s_db_shown >= 0 && s_db_age < 1.0f) {
        return;
    }
    s_db_age = 0;
    if (!mic_noise_ready()) {
        return;
    }
    int db = static_cast<int>(mic_noise_db() + 0.5f);
    if (db < 0) {
        db = 0;
    }
    if (db > 120) {
        db = 120;
    }
    s_db_shown = db;
}

void DrawDb() {
    if (s_db_shown < 0) {
        return;
    }
    char text[12];
    std::snprintf(text, sizeof(text), "%d", s_db_shown);
    const int num_w = font_measure(text, 7);
    const int num_h = font_line_height(text, 7);
    // 预览里 db 大约 12 像素高，这里略放大到 16 像素。字模是 43 像素，按 16/43 缩小。
    constexpr int kDbScale = 16 * 256 / 43;
    const int db_w = font_measure("db", 3) * kDbScale / 256;
    constexpr int kGap = 3;
    constexpr int kRight = 230;
    const int x = kRight - num_w - kGap - db_w;
    const int y = 240 - 10 - num_h;
    font_draw(x, y, text, 7, Rgb565(220, 246, 255));
    const int db_cx = x + num_w + kGap + db_w / 2;
    const int db_cy = y + num_h - 9;
    font_draw_pop("db", 3, db_cx, db_cy, Rgb565(130, 196, 220), kDbScale, 0);
}

}  // namespace

void bars_color(uint8_t* r, uint8_t* g, uint8_t* b) {
    Ensure();
    const Ink c = Unpack(s_ink.load());
    *r = static_cast<uint8_t>(c.r);
    *g = static_cast<uint8_t>(c.g);
    *b = static_cast<uint8_t>(c.b);
}

void bars_apply(uint8_t r, uint8_t g, uint8_t b) {
    Ensure();
    const uint32_t ink = (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
    s_ink.store(ink);
    Remember(ink);
}

void bars_frame(float dt_sec, bool entered) {
    Ensure();
    if (entered) {
        s_hist_n = 0;
        s_time = 0;
        s_db_shown = -1;
        s_db_age = 0;
        mic_on_enter();
    }
    if (dt_sec > 0.1f) {
        dt_sec = 0.1f;
    }
    s_time += dt_sec;
    mic_poll(dt_sec);
    StepDb(dt_sec);

    const bool live = mic_live();
    int beat = live ? mic_beat() : static_cast<int>(Kick(s_time) * 255.0f);
    if (live) {
        // 轻声时中心光晕不要跟着自动增益一起胀满。
        beat = beat * beat / 255;
    }
    s_slot = (s_slot + 1) % 3;
    Pt* pts = s_hist[s_slot];
    if (live) {
        BuildLive(pts);
    } else {
        BuildSynthetic(s_time, beat, pts);
    }
    if (s_hist_n < 3) {
        ++s_hist_n;
    }

    Ink glow, old, mid, main, core, hot;
    Shades(&glow, &old, &mid, &main, &core, &hot);
    display_copy_bg(true);
    DrawGlow(22 + beat * 28 / 255, glow.r, glow.g, glow.b, false);
    if (s_hist_n >= 3) {
        DrawRing(s_hist[(s_slot + 1) % 3], old, 4);
    }
    if (s_hist_n >= 2) {
        DrawRing(s_hist[(s_slot + 2) % 3], mid, 5);
    }
    DrawRing(pts, main, 6);
    DrawRing(pts, core, 1);
    DrawGlow(14 + beat * 34 / 255, hot.r, hot.g, hot.b, true);
    DrawDb();
    display_flush_full();
}
