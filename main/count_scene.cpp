#include "count_scene.hpp"

#include "assets.hpp"
#include "display.hpp"

#include <nvs.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

constexpr int kPool = 176;
constexpr int kRing = 24;
constexpr float kTick = 1.0f;
constexpr float kFinale = 4.5f;
constexpr int kNumY = 120;

constexpr int8_t kRingX[kRing] = {64, 62, 55, 45, 32, 17, 0, -17, -32, -45, -55, -62, -64, -62, -55, -45, -32, -17, 0, 17, 32, 45, 55, 62};
constexpr int8_t kRingY[kRing] = {0, 17, 32, 45, 55, 62, 64, 62, 55, 45, 32, 17, 0, -17, -32, -45, -55, -62, -64, -62, -55, -45, -32, -17};

constexpr int kLineMax = 216;
constexpr int kWordsMax = 16;

struct Spark {
    int16_t x;
    int16_t y;
    int16_t vx;
    int16_t vy;
    uint8_t life;
    uint8_t tint;
};

Spark* s_sparks = nullptr;
uint32_t s_rng = 0xC0FFEEU;
float s_time = 0;
int s_mark = -1;
char s_words[2][kWordsMax + 1] = {"Happy New Year", "Happy New Year"};
std::atomic<uint8_t> s_words_i{0};
std::atomic<uint32_t> s_ink{0xFFC14Au};
std::atomic<uint8_t> s_from{10};
std::atomic<uint8_t> s_to{1};
std::atomic<bool> s_restart{false};
std::atomic<bool> s_ready{false};
uint8_t s_pal[5][3] = {
    {255, 193, 74}, {255, 236, 210}, {255, 214, 140}, {180, 120, 40}, {120, 72, 24},
};

bool EnsureBuf() {
    if (s_sparks != nullptr) {
        return true;
    }
    s_sparks = static_cast<Spark*>(std::malloc(sizeof(Spark) * kPool));
    if (s_sparks != nullptr) {
        std::memset(s_sparks, 0, sizeof(Spark) * kPool);
    }
    return s_sparks != nullptr;
}

uint8_t Rnd() {
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return static_cast<uint8_t>(s_rng >> 16);
}

const uint8_t* Palette() { return &s_pal[0][0]; }

uint8_t Mix(uint8_t c, uint8_t toward, int amt) {
    return static_cast<uint8_t>((c * (255 - amt) + toward * amt) / 255);
}

void ApplyInk(uint32_t ink) {
    const uint8_t r = static_cast<uint8_t>((ink >> 16) & 0xFF);
    const uint8_t g = static_cast<uint8_t>((ink >> 8) & 0xFF);
    const uint8_t b = static_cast<uint8_t>(ink & 0xFF);
    s_pal[0][0] = r;
    s_pal[0][1] = g;
    s_pal[0][2] = b;
    s_pal[1][0] = Mix(r, 255, 170);
    s_pal[1][1] = Mix(g, 255, 170);
    s_pal[1][2] = Mix(b, 255, 170);
    s_pal[2][0] = Mix(r, 255, 70);
    s_pal[2][1] = Mix(g, 255, 70);
    s_pal[2][2] = Mix(b, 255, 70);
    s_pal[3][0] = static_cast<uint8_t>(r * 3 / 5);
    s_pal[3][1] = static_cast<uint8_t>(g * 3 / 5);
    s_pal[3][2] = static_cast<uint8_t>(b * 3 / 5);
    s_pal[4][0] = static_cast<uint8_t>(r * 2 / 5);
    s_pal[4][1] = static_cast<uint8_t>(g * 2 / 5);
    s_pal[4][2] = static_cast<uint8_t>(b * 2 / 5);
}

void Plot(int x, int y, uint16_t color) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    display_fb()[y * kScreenW + x] = color;
}

uint16_t Shade(int tint, int scale) {
    if (scale < 0) {
        scale = 0;
    } else if (scale > 255) {
        scale = 255;
    }
    const uint8_t* pal = Palette() + tint * 3;
    return Rgb565(static_cast<uint8_t>(pal[0] * scale / 255), static_cast<uint8_t>(pal[1] * scale / 255),
                  static_cast<uint8_t>(pal[2] * scale / 255));
}

int FindFree() {
    int oldest = 0;
    for (int i = 0; i < kPool; ++i) {
        if (s_sparks[i].life == 0) {
            return i;
        }
        if (s_sparks[i].life < s_sparks[oldest].life) {
            oldest = i;
        }
    }
    return oldest;
}

void Spawn(int x, int y, int ang, int speed, int tint, int life) {
    Spark& spark = s_sparks[FindFree()];
    spark.x = static_cast<int16_t>(x << 4);
    spark.y = static_cast<int16_t>(y << 4);
    spark.vx = static_cast<int16_t>(kRingX[ang] * speed / 64);
    spark.vy = static_cast<int16_t>(kRingY[ang] * speed / 64);
    spark.life = static_cast<uint8_t>(life);
    spark.tint = static_cast<uint8_t>(tint);
}

void Burst(int x, int y, int tint, int count, int speed) {
    for (int i = 0; i < count; ++i) {
        const int ang = (i * kRing / count + (Rnd() & 1)) % kRing;
        const int sp = speed + static_cast<int>(Rnd() % 21) - 8;
        Spawn(x, y, ang, sp, (tint + (i & 3)) % 5, 20 + static_cast<int>(Rnd() % 8));
    }
    for (int i = 0; i < count / 2; ++i) {
        Spawn(x, y, (i * 2) % kRing, speed / 2 + 8, 1, 12);
    }
}

void BoomAround(int cx, int cy) {
    Burst(cx, cy, 1, 28, 200);
    Burst(cx - 62, cy - 36, 0, 16, 156);
    Burst(cx + 62, cy - 28, 3, 16, 156);
    Burst(cx, cy - 58, 2, 14, 140);
}

void StepSparks() {
    for (int si = 0; si < kPool; ++si) {
        Spark& spark = s_sparks[si];
        if (spark.life == 0) {
            continue;
        }
        spark.x = static_cast<int16_t>(spark.x + spark.vx);
        spark.y = static_cast<int16_t>(spark.y + spark.vy);
        spark.vx = static_cast<int16_t>((spark.vx * 30) >> 5);
        spark.vy = static_cast<int16_t>((spark.vy * 30) >> 5);
        spark.vy = static_cast<int16_t>(spark.vy + 7);
        spark.life = static_cast<uint8_t>(spark.life - 1);
        if (spark.y > (250 << 4) || spark.x < (-16 << 4) || spark.x > (256 << 4)) {
            spark.life = 0;
        }
    }
}

void DrawSparks() {
    for (int si = 0; si < kPool; ++si) {
        const Spark& spark = s_sparks[si];
        if (spark.life == 0) {
            continue;
        }
        const int bri = spark.life * 14 > 255 ? 255 : spark.life * 14;
        for (int i = 0; i < 4; ++i) {
            const int scale = bri - i * 48;
            if (scale < 36) {
                continue;
            }
            const int x = (spark.x - spark.vx * i) >> 4;
            const int y = (spark.y - spark.vy * i) >> 4;
            const uint16_t color = Shade(spark.tint, scale);
            Plot(x, y, color);
            if (i == 0) {
                Plot(x + 1, y, color);
                Plot(x, y + 1, color);
                Plot(x - 1, y, Shade(spark.tint, scale / 2));
                Plot(x, y - 1, Shade(spark.tint, scale / 2));
            }
        }
    }
}

int PopScale(float u, int rest, int punch) {
    if (u < 0.12f) {
        return rest + punch - static_cast<int>(punch * 0.12f * (u / 0.12f));
    }
    if (u < 0.30f) {
        const float t = (u - 0.12f) / 0.18f;
        return rest + static_cast<int>(punch * (0.88f * (1.0f - t * t) - 0.18f * t));
    }
    if (u < 0.46f) {
        const float t = (u - 0.30f) / 0.16f;
        return rest - punch / 6 + static_cast<int>((punch / 6.0f) * t);
    }
    return rest;
}

float Hop(float u) {
    if (u >= 0.42f) {
        return 0.0f;
    }
    return -15.0f * std::sin(u / 0.42f * 3.1415926f);
}

void DrawPop(const char* text, int size, int cy, uint16_t glow, uint16_t ink, float u, int rest, int punch, int bold) {
    const int scale = PopScale(u, rest, punch);
    const int y = cy + static_cast<int>(Hop(u));
    const uint16_t face = u < 0.08f ? Rgb565(255, 255, 255) : ink;
    if (bold > 0) {
        font_draw_pop(text, size, kScreenW / 2, y, glow, scale, bold + 2);
    } else {
        font_draw_pop(text, size, kScreenW / 2, y, glow, scale + 18, 0);
    }
    font_draw_pop(text, size, kScreenW / 2, y, face, scale, bold);
}

bool OkChar(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == ' ' || c == '!' || c == '?' ||
           c == '.' || c == ',' || c == '\'' || c == '-' || c == '&';
}

void CleanWords(char* dst, const char* src) {
    int n = 0;
    bool space = true;
    for (int i = 0; src != nullptr && src[i] != 0 && n < kWordsMax; ++i) {
        const char c = src[i];
        if (!OkChar(c)) {
            continue;
        }
        if (c == ' ') {
            if (space) {
                continue;
            }
            space = true;
        } else {
            space = false;
        }
        dst[n++] = c;
    }
    while (n > 0 && dst[n - 1] == ' ') {
        --n;
    }
    dst[n] = 0;
    if (n == 0) {
        std::snprintf(dst, kWordsMax + 1, "Happy New Year");
    }
}

void PublishWords(const char* words) {
    const uint8_t next = static_cast<uint8_t>(s_words_i.load() ^ 1);
    std::snprintf(s_words[next], sizeof(s_words[next]), "%s", words);
    s_words_i.store(next);
}

void SaveCfg(const char* words, uint32_t ink, uint8_t from, uint8_t to) {
    nvs_handle_t handle = 0;
    if (nvs_open("count", NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    nvs_set_str(handle, "words", words);
    nvs_set_u32(handle, "ink", ink);
    nvs_set_u8(handle, "from", from);
    nvs_set_u8(handle, "to", to);
    nvs_commit(handle);
    nvs_close(handle);
}

void LoadCfg() {
    if (s_ready.load()) {
        return;
    }
    nvs_handle_t handle = 0;
    char words[kWordsMax + 1] = "Happy New Year";
    uint32_t ink = 0xFFC14Au;
    uint8_t from = 10;
    uint8_t to = 1;
    if (nvs_open("count", NVS_READONLY, &handle) == ESP_OK) {
        size_t len = sizeof(words);
        if (nvs_get_str(handle, "words", words, &len) != ESP_OK) {
            std::snprintf(words, sizeof(words), "Happy New Year");
        }
        nvs_get_u32(handle, "ink", &ink);
        nvs_get_u8(handle, "from", &from);
        nvs_get_u8(handle, "to", &to);
        nvs_close(handle);
    }
    char clean[kWordsMax + 1];
    CleanWords(clean, words);
    PublishWords(clean);
    if (from > 60) {
        from = 60;
    }
    if (to > 60) {
        to = 60;
    }
    if (s_ready.load()) {
        return;
    }
    s_ink.store(ink);
    s_from.store(from);
    s_to.store(to);
    s_ready.store(true);
}

int Steps() {
    const int from = s_from.load();
    const int to = s_to.load();
    int n = to >= from ? to - from : from - to;
    n += 1;
    if (n > 61) {
        n = 61;
    }
    return n;
}

void SplitLines(const char* text, char* top, char* bot, bool* two) {
    *two = false;
    top[0] = 0;
    bot[0] = 0;
    if (font_measure(text, 3) <= kLineMax) {
        std::snprintf(top, kWordsMax + 1, "%s", text);
        return;
    }
    int best = -1;
    int best_gap = 10000;
    for (int i = 0; text[i] != 0; ++i) {
        if (text[i] != ' ') {
            continue;
        }
        char left[kWordsMax + 1];
        char right[kWordsMax + 1];
        const int ln = i < kWordsMax ? i : kWordsMax;
        std::memcpy(left, text, static_cast<size_t>(ln));
        left[ln] = 0;
        std::snprintf(right, sizeof(right), "%s", text + i + 1);
        if (left[0] == 0 || right[0] == 0) {
            continue;
        }
        const int lw = font_measure(left, 3);
        const int rw = font_measure(right, 3);
        if (lw > kLineMax || rw > kLineMax) {
            continue;
        }
        const int gap = lw > rw ? lw - rw : rw - lw;
        if (gap < best_gap) {
            best_gap = gap;
            best = i;
        }
    }
    if (best < 0) {
        std::snprintf(top, kWordsMax + 1, "%s", text);
        return;
    }
    const int ln = best < kWordsMax ? best : kWordsMax;
    std::memcpy(top, text, static_cast<size_t>(ln));
    top[ln] = 0;
    std::snprintf(bot, kWordsMax + 1, "%s", text + best + 1);
    *two = true;
}

void DrawLine(const char* text, int y, uint16_t glow, uint16_t face, int scale) {
    font_draw_pop(text, 3, kScreenW / 2, y, glow, scale, 2);
    font_draw_pop(text, 3, kScreenW / 2, y, face, scale, 1);
}

void Run(float dt_sec, bool entered) {
    if (!EnsureBuf()) {
        return;
    }
    LoadCfg();
    if (entered || s_restart.exchange(false)) {
        s_time = 0;
        s_mark = -1;
        std::memset(s_sparks, 0, sizeof(Spark) * kPool);
    }
    const uint32_t ink_rgb = s_ink.load();
    ApplyInk(ink_rgb);
    const uint8_t fr = static_cast<uint8_t>((ink_rgb >> 16) & 0xFF);
    const uint8_t fg = static_cast<uint8_t>((ink_rgb >> 8) & 0xFF);
    const uint8_t fb = static_cast<uint8_t>(ink_rgb & 0xFF);
    const uint16_t face_col = Rgb565(fr, fg, fb);
    const uint16_t glow_col = Rgb565(static_cast<uint8_t>(fr * 3 / 5), static_cast<uint8_t>(fg * 3 / 5),
                                     static_cast<uint8_t>(fb * 3 / 5));
    const int steps = Steps();
    const int from = s_from.load();
    const int to = s_to.load();
    const int dir = to >= from ? 1 : -1;
    float step = dt_sec > 0.0f ? dt_sec : 0.05f;
    if (step > 0.1f) {
        step = 0.1f;
    }
    s_time += step;
    const float period = static_cast<float>(steps) * kTick + kFinale;
    const float cycle = std::fmod(s_time, period);
    const bool finale = cycle >= static_cast<float>(steps) * kTick;
    const int tick = finale ? steps : static_cast<int>(cycle / kTick);
    const float local = finale ? cycle - static_cast<float>(steps) * kTick : cycle - tick * kTick;
    const int phase = finale ? 100 + static_cast<int>(local / 0.32f) : tick;
    if (phase != s_mark) {
        s_mark = phase;
        if (!finale) {
            BoomAround(kScreenW / 2, kNumY);
        } else if (phase == 100) {
            BoomAround(kScreenW / 2, kNumY);
            Burst(40, 40, 0, 16, 170);
            Burst(200, 46, 3, 16, 170);
            Burst(36, 176, 2, 14, 150);
            Burst(204, 170, 4, 14, 150);
        } else {
            const int x = 24 + static_cast<int>(Rnd() % 192);
            const int lower = (Rnd() & 1) != 0;
            const int y = lower ? 150 + static_cast<int>(Rnd() % 64) : 18 + static_cast<int>(Rnd() % 72);
            Burst(x, y, static_cast<int>(Rnd() % 5), 16, 160);
            const int x2 = 24 + static_cast<int>(Rnd() % 192);
            const int y2 = (Rnd() & 1) != 0 ? 150 + static_cast<int>(Rnd() % 64) : 18 + static_cast<int>(Rnd() % 72);
            Burst(x2, y2, static_cast<int>(Rnd() % 5), 12, 140);
        }
    }

    StepSparks();
    display_copy_bg(true);
    DrawSparks();
    if (!finale) {
        char text[16];
        int value = from + dir * tick;
        if (value < 0) {
            value = 0;
        }
        std::snprintf(text, sizeof(text), "%d", value);
        DrawPop(text, 2, kNumY, glow_col, face_col, local, 500, 150, 2);
    } else {
        char top[kWordsMax + 1];
        char bot[kWordsMax + 1];
        bool two = false;
        SplitLines(s_words[s_words_i.load()], top, bot, &two);
        const int scale = PopScale(local, 256, 24);
        const int hop = static_cast<int>(Hop(local));
        const uint16_t face = local < 0.08f ? Rgb565(255, 255, 255) : face_col;
        if (!two) {
            DrawLine(top, kNumY + hop, glow_col, face, scale);
        } else {
            DrawLine(top, kNumY - 22 + hop, glow_col, face, scale);
            DrawLine(bot, kNumY + 22 + hop, glow_col, face, scale);
        }
    }
    display_flush_full();
}

}  // namespace

void count_release() {
    std::free(s_sparks);
    s_sparks = nullptr;
}

void count_year_frame(float dt_sec, bool entered) { Run(dt_sec, entered); }

void count_birth_frame(float dt_sec, bool entered) { Run(dt_sec, entered); }

void count_status(CountShown* out) {
    if (out == nullptr) {
        return;
    }
    LoadCfg();
    const uint32_t ink = s_ink.load();
    std::snprintf(out->words, sizeof(out->words), "%s", s_words[s_words_i.load()]);
    out->r = static_cast<uint8_t>((ink >> 16) & 0xFF);
    out->g = static_cast<uint8_t>((ink >> 8) & 0xFF);
    out->b = static_cast<uint8_t>(ink & 0xFF);
    out->from_n = s_from.load();
    out->to_n = s_to.load();
}

bool count_apply(const char* words, uint8_t r, uint8_t g, uint8_t b, uint8_t from_n, uint8_t to_n) {
    char clean[kWordsMax + 1];
    CleanWords(clean, words);
    if (from_n > 60) {
        from_n = 60;
    }
    if (to_n > 60) {
        to_n = 60;
    }
    const uint32_t ink = (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
    PublishWords(clean);
    s_ink.store(ink);
    s_from.store(from_n);
    s_to.store(to_n);
    s_ready.store(true);
    s_restart.store(true);
    SaveCfg(clean, ink, from_n, to_n);
    return true;
}
