#include "bars_scene.hpp"

#include "display.hpp"
#include "fx.hpp"
#include "mic.hpp"

#include <nvs.h>

#include <atomic>
#include <cmath>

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
    const int radius = 82 + sample * 16 / 127;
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

void DrawRing(const Pt* pts, uint16_t color, int width) {
    for (int i = 0; i < kN; ++i) {
        const Pt& a = pts[i];
        const Pt& b = pts[(i + 1) % kN];
        AddLine(a.x, a.y, b.x, b.y, color, width);
    }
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
        mic_on_enter();
    }
    if (dt_sec > 0.1f) {
        dt_sec = 0.1f;
    }
    s_time += dt_sec;
    mic_poll(dt_sec);

    const bool live = mic_live();
    const int beat = live ? mic_beat() : static_cast<int>(Kick(s_time) * 255.0f);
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
        DrawRing(s_hist[(s_slot + 1) % 3], Rgb565(static_cast<uint8_t>(old.r), static_cast<uint8_t>(old.g), static_cast<uint8_t>(old.b)), 2);
    }
    if (s_hist_n >= 2) {
        DrawRing(s_hist[(s_slot + 2) % 3], Rgb565(static_cast<uint8_t>(mid.r), static_cast<uint8_t>(mid.g), static_cast<uint8_t>(mid.b)), 2);
    }
    DrawRing(pts, Rgb565(static_cast<uint8_t>(main.r), static_cast<uint8_t>(main.g), static_cast<uint8_t>(main.b)), 4);
    DrawRing(pts, Rgb565(static_cast<uint8_t>(core.r), static_cast<uint8_t>(core.g), static_cast<uint8_t>(core.b)), 1);
    DrawGlow(14 + beat * 34 / 255, hot.r, hot.g, hot.b, true);
    display_flush_full();
}
