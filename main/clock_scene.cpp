#include "clock_scene.hpp"

#include "display.hpp"
#include "mic.hpp"
#include "wifi_time.hpp"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <sys/time.h>

#if defined(ESP_PLATFORM)
#include <nvs.h>
#endif

namespace {

constexpr int kCx = 120;
constexpr int kCy = 120;
constexpr int kOuter = 60;
constexpr int kInner = 24;
constexpr float kRIn = 68.0f;
constexpr float kROut = 90.0f;
constexpr int kMargin = 16;
constexpr int kSparks = 36;
constexpr int kWave = 64;
constexpr float kFrame = 0.016f;

float s_demo = 10.0f * 3600.0f + 28.0f * 60.0f;
float s_time = 0;
float s_level = 0.2f;
float s_pulse = 0;
float s_kick = 0;
float s_next_pulse = 0.5f;
uint32_t s_seed = 12345;
bool s_tz = false;
bool s_ready = false;
bool s_loaded = false;

std::atomic<uint8_t> s_theme{0};
std::atomic<uint8_t> s_amp{5};
std::atomic<uint8_t> s_gain{100};

float s_outer_c[kOuter];
float s_outer_s[kOuter];
float s_inner_c[kInner];
float s_inner_s[kInner];

struct Spark {
    float x;
    float y;
    float vx;
    float vy;
    float life;
};

Spark s_sparks[kSparks];
int s_spark_n = 0;

struct ClockNow {
    int year;
    int month;
    int day;
    int hour;
    int minute;
    int second;
};

struct Rgb {
    int r;
    int g;
    int b;
};

struct Theme {
    Rgb bg;
    Rgb dim;
    Rgb bright;
    Rgb accent;
    Rgb text;
    Rgb scatter;
};

constexpr Theme kThemes[4] = {
    {{23, 17, 28}, {74, 58, 85}, {255, 233, 210}, {255, 93, 143}, {255, 255, 255}, {255, 143, 181}},
    {{15, 26, 23}, {60, 90, 78}, {234, 255, 226}, {55, 224, 160}, {234, 255, 226}, {127, 232, 189}},
    {{14, 18, 32}, {58, 69, 104}, {230, 236, 255}, {93, 139, 255}, {230, 236, 255}, {143, 173, 255}},
    {{26, 18, 13}, {90, 68, 51}, {255, 230, 194}, {255, 122, 77}, {255, 230, 194}, {255, 164, 125}},
};

constexpr uint8_t kDigit[10][7] = {
    {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},
    {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},
    {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F},
    {0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E},
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02},
    {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E},
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E},
    {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C},
};

constexpr uint8_t kSlash[7] = {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10};

float Rnd() {
    s_seed = (s_seed * 1103515245u + 12345u) & 0x7fffffffu;
    return static_cast<float>(s_seed) / 2147483647.0f;
}

uint16_t To565(Rgb c) {
    auto clamp = [](int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); };
    return Rgb565(static_cast<uint8_t>(clamp(c.r)), static_cast<uint8_t>(clamp(c.g)), static_cast<uint8_t>(clamp(c.b)));
}

Rgb Lerp(Rgb a, Rgb b, float t) {
    if (t < 0.0f) {
        t = 0.0f;
    }
    if (t > 1.0f) {
        t = 1.0f;
    }
    return {static_cast<int>(a.r + (b.r - a.r) * t), static_cast<int>(a.g + (b.g - a.g) * t),
            static_cast<int>(a.b + (b.b - a.b) * t)};
}

const Theme& CurrentTheme() {
    uint8_t theme = s_theme.load();
    if (theme > 3) {
        theme = 0;
    }
    return kThemes[theme];
}

void Plot(int x, int y, uint16_t color) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    display_fb()[y * kScreenW + x] = color;
}

void FillRect(int x, int y, int w, int h, uint16_t color) {
    for (int yy = 0; yy < h; ++yy) {
        for (int xx = 0; xx < w; ++xx) {
            Plot(x + xx, y + yy, color);
        }
    }
}

void DrawSquare(int cx, int cy, int size, uint16_t color) {
    FillRect(cx - size / 2, cy - size / 2, size, size, color);
}

void EnsureTables() {
    if (s_ready) {
        return;
    }
    constexpr float kDeg = 0.017453292f;
    for (int i = 0; i < kOuter; ++i) {
        const float a = static_cast<float>(i * 6 - 90) * kDeg;
        s_outer_c[i] = std::cos(a);
        s_outer_s[i] = std::sin(a);
    }
    for (int i = 0; i < kInner; ++i) {
        const float a = static_cast<float>(i * 15 - 90) * kDeg;
        s_inner_c[i] = std::cos(a);
        s_inner_s[i] = std::sin(a);
    }
    s_ready = true;
}

void LoadSettings() {
    if (s_loaded) {
        return;
    }
    s_loaded = true;
#if defined(ESP_PLATFORM)
    nvs_handle_t handle = 0;
    if (nvs_open("clock", NVS_READONLY, &handle) != ESP_OK) {
        return;
    }
    uint8_t theme = 0;
    uint8_t amp = 5;
    uint8_t gain = 100;
    nvs_get_u8(handle, "theme", &theme);
    nvs_get_u8(handle, "amp", &amp);
    nvs_get_u8(handle, "gain", &gain);
    nvs_close(handle);
    if (theme > 3) {
        theme = 0;
    }
    if (amp > 10) {
        amp = 10;
    }
    if (gain < 50) {
        gain = 50;
    }
    if (gain > 200) {
        gain = 200;
    }
    s_theme.store(theme);
    s_amp.store(amp);
    s_gain.store(gain);
#endif
}

void Remember() {
#if defined(ESP_PLATFORM)
    nvs_handle_t handle = 0;
    if (nvs_open("clock", NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    nvs_set_u8(handle, "theme", s_theme.load());
    nvs_set_u8(handle, "amp", s_amp.load());
    nvs_set_u8(handle, "gain", s_gain.load());
    nvs_commit(handle);
    nvs_close(handle);
#endif
}

ClockNow ReadClock(float dt_sec) {
    if (!s_tz) {
        setenv("TZ", "CST-8", 1);
        tzset();
        s_tz = true;
    }
    ClockNow now{};
    if (time_valid()) {
        timeval tv{};
        gettimeofday(&tv, nullptr);
        tm local{};
        localtime_r(&tv.tv_sec, &local);
        now.year = local.tm_year + 1900;
        now.month = local.tm_mon + 1;
        now.day = local.tm_mday;
        now.hour = local.tm_hour;
        now.minute = local.tm_min;
        now.second = local.tm_sec;
        return now;
    }
    const float step = dt_sec > 0.0f ? dt_sec : 0.05f;
    s_demo += step > 0.1f ? 0.1f : step;
    const int total = static_cast<int>(s_demo);
    now.second = total % 60;
    now.minute = (total / 60) % 60;
    now.hour = (total / 3600) % 24;
    now.year = 2026;
    now.month = 12;
    now.day = 22;
    return now;
}

float MicLevel() {
    int16_t wave[kWave];
    mic_wave(wave, kWave);
    int peak = 0;
    for (int i = 0; i < kWave; ++i) {
        const int sample = wave[i] < 0 ? -wave[i] : wave[i];
        if (sample > peak) {
            peak = sample;
        }
    }
    const float wave_level = static_cast<float>(peak) / 127.0f;
    const float beat_level = static_cast<float>(mic_beat()) / 255.0f;
    return wave_level > beat_level ? wave_level : beat_level;
}

void SpawnSpark(float speed) {
    if (s_spark_n >= kSparks) {
        return;
    }
    const float a = Rnd() * 6.2831853f;
    const float c = std::cos(a);
    const float s = std::sin(a);
    Spark& p = s_sparks[s_spark_n++];
    p.x = static_cast<float>(kCx) + c * kROut;
    p.y = static_cast<float>(kCy) + s * kROut;
    p.vx = c * speed;
    p.vy = s * speed;
    p.life = 1.0f;
}

void UpdateLevel(float dt, bool live) {
    float target = 0.0f;
    if (live) {
        target = MicLevel();
    } else {
        target = 0.16f + Rnd() * 0.08f;
        if (s_time >= s_next_pulse) {
            s_pulse = 0.62f + Rnd() * 0.36f;
            s_next_pulse = s_time + 1.4f + Rnd() * 2.4f;
        }
        s_pulse *= std::exp(-dt / 0.22f);
        target += s_pulse;
    }
    target *= static_cast<float>(s_gain.load()) / 100.0f;
    if (target > 1.0f) {
        target = 1.0f;
    }
    const float k = target > s_level ? 0.45f : 0.10f;
    const float frames = dt / kFrame;
    const float alpha = 1.0f - std::pow(1.0f - k, frames);
    const float before = s_level;
    s_level += (target - s_level) * alpha;
    if (s_level > before + 0.12f && s_level > 0.38f) {
        s_kick = s_level;
        const int burst = 4 + static_cast<int>(s_level * 8.0f);
        for (int i = 0; i < burst; ++i) {
            SpawnSpark(1.6f + s_level * 2.8f);
        }
    }
    s_kick *= std::exp(-dt / 0.28f);
}

void DrawRing(const ClockNow& now) {
    const Theme& th = CurrentTheme();
    const float amp = static_cast<float>(s_amp.load());
    const float push = s_kick * 12.0f;
    const int hr = now.hour % 24;
    for (int i = 0; i < kInner; ++i) {
        const bool active = i == hr;
        const bool near = std::abs(i - hr) <= 1;
        const float jx = (Rnd() - 0.5f) * 2.0f * amp * s_level;
        const float jy = (Rnd() - 0.5f) * 2.0f * amp * s_level;
        const float r = kRIn + jx + push * 0.55f;
        const int x = kCx + static_cast<int>(std::lround(s_inner_c[i] * r));
        const int y = kCy + static_cast<int>(std::lround(s_inner_s[i] * r + jy));
        Rgb col = active ? th.accent : Lerp(th.dim, th.bright, near ? 0.55f + s_level * 0.45f : 0.2f + s_level * 0.35f);
        int size = active ? 5 : 3;
        if (s_level > 0.55f) {
            size += 1;
        }
        DrawSquare(x, y, size, To565(col));
    }

    for (int i = 0; i < kOuter; ++i) {
        const bool passed = i <= now.minute;
        const bool is_sec = i == now.second;
        const float jx = (Rnd() - 0.5f) * 2.0f * amp * s_level;
        const float jy = (Rnd() - 0.5f) * 2.0f * amp * s_level;
        float r = kROut + jx + push;
        if (r > 102.0f) {
            r = 102.0f;
        }
        if (r < 80.0f) {
            r = 80.0f;
        }
        const int x = kCx + static_cast<int>(std::lround(s_outer_c[i] * r));
        const int y = kCy + static_cast<int>(std::lround(s_outer_s[i] * r + jy));
        Rgb col = th.dim;
        int size = 2;
        if (is_sec) {
            col = th.accent;
            size = 5;
        } else if (passed) {
            col = Lerp(th.dim, th.bright, 0.55f + s_level * 0.45f);
            size = 3;
        } else {
            col = Lerp(th.dim, th.bright, 0.1f + s_level * 0.25f);
            size = 2;
        }
        if (s_level > 0.55f) {
            size += 1;
        }
        DrawSquare(x, y, size, To565(col));
    }
}

void StepSparks(float dt) {
    const Theme& th = CurrentTheme();
    const float frames = dt / kFrame;
    if (s_level > 0.42f && Rnd() < s_level * 0.7f) {
        SpawnSpark(1.2f + s_level * 2.4f);
    }

    int kept = 0;
    for (int i = 0; i < s_spark_n; ++i) {
        Spark p = s_sparks[i];
        p.x += p.vx * frames;
        p.y += p.vy * frames;
        p.life -= 0.035f * frames;
        const int sx = static_cast<int>(std::lround(p.x));
        const int sy = static_cast<int>(std::lround(p.y));
        if (p.life <= 0.0f || sx < kMargin || sy < kMargin || sx > 239 - kMargin - 2 ||
            sy > 239 - kMargin - 2) {
            continue;
        }
        Rgb col{static_cast<int>(th.scatter.r * p.life), static_cast<int>(th.scatter.g * p.life),
                static_cast<int>(th.scatter.b * p.life)};
        FillRect(sx, sy, 3, 3, To565(col));
        s_sparks[kept++] = p;
    }
    s_spark_n = kept;
}

void DrawGlyphBold(int x, int y, const uint8_t* rows, int pitch, int thick, uint16_t color) {
    for (int row = 0; row < 7; ++row) {
        for (int col = 0; col < 5; ++col) {
            if ((rows[row] & (0x10 >> col)) == 0) {
                continue;
            }
            FillRect(x + col * pitch, y + row * pitch, thick, thick, color);
        }
    }
}

void DrawGlyphBoldHalf(int x, int y, const uint8_t* rows, int thick, uint16_t color) {
    // 字号 1.5：格子间距按 3/2 像素走，笔画粗细仍用 thick。
    for (int row = 0; row < 7; ++row) {
        for (int col = 0; col < 5; ++col) {
            if ((rows[row] & (0x10 >> col)) == 0) {
                continue;
            }
            FillRect(x + (col * 3) / 2, y + (row * 3) / 2, thick, thick, color);
        }
    }
}

void DrawTime(const ClockNow& now) {
    const Theme& th = CurrentTheme();
    constexpr int kPitch = 4;
    constexpr int kThick = 3;
    constexpr int kDigitW = 4 * kPitch + kThick;
    constexpr int kDigitH = 6 * kPitch + kThick;
    constexpr int kGap = 5;
    constexpr int kColon = 4;
    const int total = kDigitW * 4 + kGap * 3 + kColon;
    int x = kCx - total / 2;
    const int y = kCy - kDigitH / 2 - 6;
    const uint16_t ink = To565(th.text);
    const int digits[4] = {now.hour / 10, now.hour % 10, now.minute / 10, now.minute % 10};
    for (int i = 0; i < 4; ++i) {
        DrawGlyphBold(x, y, kDigit[digits[i]], kPitch, kThick, ink);
        x += kDigitW + kGap;
        if (i == 1) {
            FillRect(x, y + kDigitH / 2 - 6, 3, 3, ink);
            FillRect(x, y + kDigitH / 2 + 3, 3, 3, ink);
            x += kColon + kGap;
        }
    }

    char date[16];
    int year = now.year;
    int month = now.month;
    int day = now.day;
    if (year < 0) {
        year = 0;
    }
    if (year > 9999) {
        year = 9999;
    }
    if (month < 1) {
        month = 1;
    }
    if (month > 12) {
        month = 12;
    }
    if (day < 1) {
        day = 1;
    }
    if (day > 31) {
        day = 31;
    }
    std::snprintf(date, sizeof(date), "%04d/%02d/%02d", year, month, day);
    constexpr int kDateThick = 2;
    constexpr int kDateW = 8;
    constexpr int kDateGap = 2;
    const int date_w = 10 * kDateW + 9 * kDateGap;
    int dx = kCx - date_w / 2;
    const int dy = y + kDigitH + 4;
    const uint16_t date_ink = To565(Lerp(th.dim, th.bright, 0.75f));
    for (int i = 0; date[i] != '\0'; ++i) {
        if (date[i] == '/') {
            DrawGlyphBoldHalf(dx, dy, kSlash, kDateThick, date_ink);
        } else {
            DrawGlyphBoldHalf(dx, dy, kDigit[date[i] - '0'], kDateThick, date_ink);
        }
        dx += kDateW + kDateGap;
    }
}

}  // namespace

void clock_status(uint8_t* theme, uint8_t* amp, uint8_t* gain) {
    LoadSettings();
    *theme = s_theme.load();
    *amp = s_amp.load();
    *gain = s_gain.load();
}

void clock_apply(uint8_t theme, uint8_t amp, uint8_t gain) {
    LoadSettings();
    if (theme > 3) {
        theme = 0;
    }
    if (amp > 10) {
        amp = 10;
    }
    if (gain < 50) {
        gain = 50;
    }
    if (gain > 200) {
        gain = 200;
    }
    s_theme.store(theme);
    s_amp.store(amp);
    s_gain.store(gain);
    Remember();
}

void clock_frame(float dt_sec, bool entered) {
    EnsureTables();
    LoadSettings();
    if (entered) {
        mic_on_enter();
        s_level = 0.2f;
        s_pulse = 0;
        s_kick = 0;
        s_next_pulse = s_time + 0.4f;
        s_spark_n = 0;
        s_seed = 12345;
    }
    float step = dt_sec > 0.0f ? dt_sec : 0.05f;
    if (step > 0.1f) {
        step = 0.1f;
    }
    s_time += step;
    mic_poll(step);
    const ClockNow now = ReadClock(step);
    UpdateLevel(step, mic_live());

    const uint16_t bg = To565(CurrentTheme().bg);
    uint16_t* fb = display_fb();
    for (int i = 0; i < kScreenW * kScreenH; ++i) {
        fb[i] = bg;
    }
    DrawRing(now);
    StepSparks(step);
    DrawTime(now);
    display_flush_full();
}
