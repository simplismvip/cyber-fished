#include "heart_scene.hpp"

#include "assets.hpp"
#include "display.hpp"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace {

constexpr int kCx = 120;
constexpr int kCy = 118;
constexpr int kN = 480;
constexpr float kTau = 6.2831853f;
constexpr float kBase = 4.2f;
constexpr int kSparks = 4;

struct Unit {
    int16_t x;
    int16_t y;
};

// 大数组改堆分配，给启动时 240×240 帧缓冲腾出连续 BSS/堆空间
Unit* s_unit = nullptr;
int* s_sx = nullptr;
int* s_sy = nullptr;
int* s_hit = nullptr;  // [kScreenH][8] 展平
uint8_t* s_hitn = nullptr;
bool s_ready = false;
float s_time = 0;

bool EnsureBuf() {
    if (s_unit != nullptr) {
        return true;
    }
    s_unit = static_cast<Unit*>(std::malloc(sizeof(Unit) * kN));
    s_sx = static_cast<int*>(std::malloc(sizeof(int) * kN));
    s_sy = static_cast<int*>(std::malloc(sizeof(int) * kN));
    s_hit = static_cast<int*>(std::malloc(sizeof(int) * kScreenH * 8));
    s_hitn = static_cast<uint8_t*>(std::malloc(kScreenH));
    return s_unit && s_sx && s_sy && s_hit && s_hitn;
}

void Plot(int x, int y, uint16_t color) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    display_fb()[y * kScreenW + x] = color;
}

void BuildUnit() {
    if (s_ready || !EnsureBuf()) {
        return;
    }
    for (int i = 0; i < kN; ++i) {
        const float t = i * kTau / kN;
        const float s = std::sin(t);
        const float hx = 16.0f * s * s * s;
        const float hy = 13.0f * std::cos(t) - 5.0f * std::cos(2.0f * t) - 2.0f * std::cos(3.0f * t) - std::cos(4.0f * t);
        s_unit[i].x = static_cast<int16_t>(std::lround(hx * 256.0f));
        s_unit[i].y = static_cast<int16_t>(std::lround(hy * 256.0f));
    }
    s_ready = true;
}

void AddHit(int y, int x) {
    if (static_cast<unsigned>(y) >= kScreenH || s_hitn[y] >= 8) {
        return;
    }
    s_hit[y * 8 + s_hitn[y]++] = x;
}

void Edge(int x0, int y0, int x1, int y1) {
    if (y0 == y1) {
        return;
    }
    if (y0 > y1) {
        const int tx = x0;
        const int ty = y0;
        x0 = x1;
        y0 = y1;
        x1 = tx;
        y1 = ty;
    }
    const int y_start = (y0 + 255) >> 8;
    const int y_end = (y1 + 255) >> 8;
    const int dy = y1 - y0;
    for (int y = y_start; y < y_end; ++y) {
        const int x = x0 + static_cast<int>((static_cast<int64_t>(x1 - x0) * ((y << 8) - y0)) / dy);
        AddHit(y, x);
    }
}

void Fill(int scale_q8) {
    for (int i = 0; i < kN; ++i) {
        s_sx[i] = (kCx << 8) + ((s_unit[i].x * scale_q8) >> 8);
        s_sy[i] = (kCy << 8) - ((s_unit[i].y * scale_q8) >> 8);
    }
    std::memset(s_hitn, 0, kScreenH);
    for (int i = 0; i < kN; ++i) {
        const int j = i + 1 == kN ? 0 : i + 1;
        Edge(s_sx[i], s_sy[i], s_sx[j], s_sy[j]);
    }

    const int top = kCy - ((12 * scale_q8) >> 8);
    const int bot = kCy + ((17 * scale_q8) >> 8);
    int span = bot - top;
    if (span < 1) {
        span = 1;
    }
    const int hx = kCx - (scale_q8 * 7) / 256;
    const int hy = kCy - (scale_q8 * 6) / 256;
    const int rad = (scale_q8 * 5) / 256;
    const int rad2 = rad * rad;

    for (int y = 0; y < kScreenH; ++y) {
        const int n = s_hitn[y];
        if (n < 2) {
            continue;
        }
        int* row = s_hit + y * 8;
        for (int a = 1; a < n; ++a) {
            const int key = row[a];
            int b = a;
            while (b > 0 && row[b - 1] > key) {
                row[b] = row[b - 1];
                --b;
            }
            row[b] = key;
        }
        int t = (y - top) * 256 / span;
        if (t < 0) {
            t = 0;
        } else if (t > 256) {
            t = 256;
        }
        const int red = (255 * (256 - t) + 168 * t) >> 8;
        const int green = (46 * (256 - t) + 10 * t) >> 8;
        const int blue = (58 * (256 - t) + 18 * t) >> 8;
        const uint16_t color = Rgb565(static_cast<uint8_t>(red), static_cast<uint8_t>(green), static_cast<uint8_t>(blue));
        const uint16_t rim = Rgb565(120, 10, 24);
        const uint16_t shine = Rgb565(255, 168, 174);
        for (int i = 0; i + 1 < n; i += 2) {
            int x0 = (row[i] + 255) >> 8;
            int x1 = row[i + 1] >> 8;
            if (x0 < 0) {
                x0 = 0;
            }
            if (x1 >= kScreenW) {
                x1 = kScreenW - 1;
            }
            for (int x = x0; x <= x1; ++x) {
                const int dx = x - hx;
                const int dy = y - hy;
                const bool gloss = dx * dx + dy * dy * 5 / 4 <= rad2;
                const bool edge = x <= x0 + 1 || x >= x1 - 1;
                Plot(x, y, gloss ? shine : (edge ? rim : color));
            }
        }
    }
}

float Beat(float time_sec) {
    const float p = std::fmod(time_sec, 1.15f) / 1.15f;
    auto hump = [](float x, float width) {
        if (x < 0.0f || x > width) {
            return 0.0f;
        }
        return std::sin(x / width * 3.1415926f);
    };
    return 0.075f * hump(p, 0.14f) + 0.045f * hump(p - 0.18f, 0.12f);
}

void Spark(int index, int scale_q8) {
    const float wave = std::sin(s_time * 3.2f + index * 1.3f);
    if (wave < 0.2f) {
        return;
    }
    const int bri = static_cast<int>(70 + wave * 120);
    const int at = index * (kN / kSparks);
    const int out = scale_q8 * 108 / 100;
    const int x = kCx + ((s_unit[at].x * out) >> 16);
    const int y = kCy - ((s_unit[at].y * out) >> 16);
    const uint16_t color = Rgb565(255, static_cast<uint8_t>(bri / 2), static_cast<uint8_t>(bri / 3));
    Plot(x, y, color);
}

void DrawPulse(int scale_q8, float beat) {
    const float p = std::fmod(s_time, 1.15f) / 1.15f;
    int bpm = 72;
    if (p < 0.14f) {
        bpm = 88;
    } else if (p < 0.30f && p >= 0.18f) {
        bpm = 76;
    }
    char text[3] = {static_cast<char>('0' + bpm / 10), static_cast<char>('0' + bpm % 10), 0};
    const int pop = 220 + static_cast<int>(beat * 800.0f);
    const int y = kCy + (scale_q8 * 4) / 256;
    const uint16_t face = p < 0.14f ? Rgb565(255, 248, 242) : Rgb565(255, 228, 220);
    font_draw_pop(text, 1, kCx, y, Rgb565(96, 8, 18), pop, 1);
    font_draw_pop(text, 1, kCx, y, face, pop, 0);
}

}  // namespace

void heart_frame(float dt_sec) {
    if (!EnsureBuf()) {
        return;
    }
    float step = dt_sec > 0.0f ? dt_sec : 0.05f;
    if (step > 0.1f) {
        step = 0.1f;
    }
    s_time += step;
    BuildUnit();
    const float scale = kBase * (1.0f + Beat(s_time));
    const int scale_q8 = static_cast<int>(scale * 256.0f + 0.5f);

    display_copy_bg(true);
    Fill(scale_q8);
    DrawPulse(scale_q8, Beat(s_time));
    for (int i = 0; i < kSparks; ++i) {
        Spark(i, scale_q8);
    }
    display_flush_full();
}
