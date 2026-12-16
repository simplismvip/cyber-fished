#include "info_scene.hpp"

#include "aht20.hpp"
#include "assets.hpp"
#include "display.hpp"
#include "fx.hpp"
#include "wifi_time.hpp"

#include <cstdio>
#include <ctime>

namespace {

constexpr int kDateSize = 4;
constexpr int kClockSize = 5;
constexpr int kLabelSize = 6;
constexpr int kNumSize = 7;
constexpr int kUnitSize = 8;

constexpr int kCardY = 142;
constexpr int kCardH = 56;
constexpr int kCardW = 100;
constexpr int kCardGap = 12;
constexpr int kCardLeft = (kScreenW - kCardW * 2 - kCardGap) / 2;
constexpr int kPad = 10;
constexpr int kUnitGap = 6;

struct Star {
    int x;
    int y;
    uint8_t r;
    uint8_t g;
    uint8_t b;
    int phase;
};

constexpr Star kSkyStars[] = {
    {16, 12, 245, 248, 252, 8},
    {120, 10, 255, 255, 255, 40},
    {224, 14, 200, 220, 255, 22},
    {36, 24, 255, 226, 160, 54},
    {204, 22, 220, 235, 255, 14},
    {10, 78, 245, 248, 252, 30},
    {230, 84, 180, 210, 255, 46},
    {12, 112, 255, 220, 150, 6},
    {228, 118, 230, 240, 255, 36},
};

constexpr Star kStars[] = {
    {28, 214, 80, 220, 120, 0},
    {58, 220, 60, 190, 90, 24},
    {186, 218, 255, 196, 64, 48},
    {206, 224, 70, 200, 100, 16},
};

int s_twinkle = 0;

bool InsideCard(int px, int py, int x, int y, int w, int h, int r) {
    if (px < x || py < y || px >= x + w || py >= y + h) {
        return false;
    }
    const int cx = px < x + r ? x + r : (px >= x + w - r ? x + w - 1 - r : px);
    const int cy = py < y + r ? y + r : (py >= y + h - r ? y + h - 1 - r : py);
    const int dx = px - cx;
    const int dy = py - cy;
    return dx * dx + dy * dy <= r * r;
}

void RoundRect(int x, int y, int w, int h, int r, uint16_t fill, uint16_t border) {
    uint16_t* fb = display_fb();
    for (int py = y; py < y + h; ++py) {
        if (static_cast<unsigned>(py) >= kScreenH) {
            continue;
        }
        uint16_t* row = fb + py * kScreenW;
        for (int px = x; px < x + w; ++px) {
            if (static_cast<unsigned>(px) >= kScreenW || !InsideCard(px, py, x, y, w, h, r)) {
                continue;
            }
            const bool edge = !InsideCard(px - 1, py, x, y, w, h, r) ||
                              !InsideCard(px + 1, py, x, y, w, h, r) ||
                              !InsideCard(px, py - 1, x, y, w, h, r) ||
                              !InsideCard(px, py + 1, x, y, w, h, r);
            row[px] = edge ? border : fill;
        }
    }
}

int DrawBold(int x, int y, const char* text, int size, uint16_t color, int weight) {
    const int width = font_measure(text, size);
    for (int dx = weight; dx >= 0; --dx) {
        font_draw(x + dx, y, text, size, color);
    }
    return x + width + weight;
}

void CenterText(int y, const char* text, int size, uint16_t color) {
    const int w = font_measure(text, size);
    font_draw((kScreenW - w) / 2, y, text, size, color);
}

void DrawArc(int cx, int cy) {
    constexpr int kHalf = 84;
    const uint16_t core = Rgb565(150, 210, 255);
    const uint16_t edge = Rgb565(40, 120, 220);
    for (int x = cx - kHalf; x < cx + kHalf; ++x) {
        const int dx = x - cx;
        const int y = cy + dx * dx * 8 / (kHalf * kHalf);
        int fade = 256 - dx * dx * 256 / (kHalf * kHalf);
        if (fade < 0) {
            fade = 0;
        }
        const int a = fade * 8 / 256;
        BlendPlot(x, y - 1, edge, a * 4 / 10);
        BlendPlot(x, y, core, a);
        BlendPlot(x, y + 1, edge, a * 4 / 10);
    }
}

void DrawHills() {
    FillEll(40, 250, 70, 28, Rgb565(36, 150, 62), 0);
    FillEll(130, 256, 90, 32, Rgb565(52, 176, 74), 0);
    FillEll(210, 252, 60, 26, Rgb565(40, 160, 68), 0);
    for (int i = 0; i < 12; ++i) {
        Plot(120, 214 + i, Rgb565(40, 140, 50));
        Plot(121, 214 + i, Rgb565(40, 140, 50));
    }
    FillEll(114, 216, 8, 4, Rgb565(90, 210, 80), 0);
    FillEll(128, 216, 8, 4, Rgb565(110, 220, 90), 0);
}

void DrawStarList(const Star* stars, int count) {
    for (int i = 0; i < count; ++i) {
        const Star& star = stars[i];
        const int wave = (s_twinkle + star.phase) & 63;
        const int up = wave < 32 ? wave : 63 - wave;
        const int bri = 40 + up * 6;
        const uint16_t color = Rgb565(static_cast<uint8_t>(star.r * bri / 255),
                                      static_cast<uint8_t>(star.g * bri / 255),
                                      static_cast<uint8_t>(star.b * bri / 255));
        const int rad = bri > 160 ? 2 : 1;
        FillEll(star.x, star.y, rad, rad, color, 0);
    }
}

void DrawCardText(int index, const char* title, const char* number, const char* unit) {
    const int x = kCardLeft + index * (kCardW + kCardGap) + kPad;
    const uint16_t white = Rgb565(245, 248, 252);
    const uint16_t label = Rgb565(170, 214, 226);
    font_draw(x, kCardY + 6, title, kLabelSize, label);
    const int num_y = kCardY + 24;
    const int end = DrawBold(x, num_y, number, kNumSize, white, 1);
    if (unit[0] == '\0') {
        return;
    }
    const int num_h = font_line_height(number, kNumSize);
    const int unit_h = font_line_height(unit, kUnitSize);
    font_draw(end + kUnitGap, num_y + num_h - unit_h, unit, kUnitSize, white);
}

}  // namespace

void info_frame(bool force) {
    (void)force;
    char clock[12] = "--:--:--";
    char date[48] = {};
    char status[16] = {};
    if (time_valid()) {
        const time_t now = time(nullptr);
        struct tm tm_now = {};
        localtime_r(&now, &tm_now);
        std::snprintf(clock, sizeof(clock), "%02d:%02d:%02d", tm_now.tm_hour, tm_now.tm_min,
                      tm_now.tm_sec);
        std::snprintf(date, sizeof(date), "%d年%d月%d日", tm_now.tm_year + 1900, tm_now.tm_mon + 1,
                      tm_now.tm_mday);
    } else if (wifi_connected()) {
        std::snprintf(status, sizeof(status), "对时中");
    } else {
        std::snprintf(status, sizeof(status), "未联网");
    }

    char temp_num[12] = "--";
    char humid_num[12] = "--";
    const char* temp_unit = "";
    const char* humid_unit = "";
    if (aht20_ready()) {
        std::snprintf(temp_num, sizeof(temp_num), "%.1f", aht20_temp_c());
        std::snprintf(humid_num, sizeof(humid_num), "%.0f", aht20_humidity());
        temp_unit = "°C";
        humid_unit = "%";
    }

    display_copy_bg(true);
    DrawStarList(kSkyStars, sizeof(kSkyStars) / sizeof(kSkyStars[0]));
    const uint16_t white = Rgb565(245, 248, 252);
    const uint16_t label = Rgb565(170, 214, 226);
    if (date[0] != '\0') {
        CenterText(32, date, kDateSize, white);
    } else if (status[0] != '\0') {
        CenterText(32, status, 0, label);
    }

    const int clock_w = font_measure(clock, kClockSize) + 2;
    const int clock_y = 62;
    DrawBold((kScreenW - clock_w) / 2, clock_y, clock, kClockSize, white, 2);
    DrawArc(120, clock_y + font_line_height(clock, kClockSize) + 6);

    const uint16_t fill = Rgb565(10, 28, 62);
    const uint16_t border = Rgb565(48, 110, 180);
    for (int i = 0; i < 2; ++i) {
        RoundRect(kCardLeft + i * (kCardW + kCardGap), kCardY, kCardW, kCardH, 10, fill, border);
    }
    DrawCardText(0, "温度", temp_num, temp_unit);
    DrawCardText(1, "湿度", humid_num, humid_unit);
    char ip[16] = {};
    if (wifi_ip(ip, sizeof(ip))) {
        CenterText(128, ip, 0, label);
    }
    DrawHills();
    DrawStarList(kStars, sizeof(kStars) / sizeof(kStars[0]));
    ++s_twinkle;
    display_flush_full();
}
