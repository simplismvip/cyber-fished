#include "clock_scene.hpp"

#include "display.hpp"
#include "wifi_time.hpp"

#include <cmath>
#include <cstdlib>
#include <ctime>
#include <sys/time.h>

namespace {

constexpr int kCx = 120;
constexpr int kCy = 128;
constexpr float kTau = 6.2831853f;
constexpr float kHalfPi = 1.5707963f;

float s_demo = 10.0f * 3600.0f + 32.0f * 60.0f;
float s_time = 0;
bool s_tz = false;

struct Star {
    int x;
    int y;
    float phase;
};

constexpr Star kStars[] = {
    {22, 58, 0.2f}, {208, 52, 1.4f}, {16, 150, 2.2f}, {216, 142, 0.8f}, {176, 40, 2.8f}, {46, 36, 1.8f},
};

void Plot(int x, int y, uint16_t color) {
    if (static_cast<unsigned>(x) >= kScreenW || static_cast<unsigned>(y) >= kScreenH) {
        return;
    }
    display_fb()[y * kScreenW + x] = color;
}

void Disc(int cx, int cy, int r, uint16_t color) {
    for (int y = -r; y <= r; ++y) {
        for (int x = -r; x <= r; ++x) {
            if (x * x + y * y <= r * r) {
                Plot(cx + x, cy + y, color);
            }
        }
    }
}

void FillTri(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t color) {
    const int minx = std::min(x0, std::min(x1, x2));
    const int maxx = std::max(x0, std::max(x1, x2));
    const int miny = std::min(y0, std::min(y1, y2));
    const int maxy = std::max(y0, std::max(y1, y2));
    auto edge = [](int ax, int ay, int bx, int by, int px, int py) {
        return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
    };
    for (int y = miny; y <= maxy; ++y) {
        for (int x = minx; x <= maxx; ++x) {
            const int w0 = edge(x1, y1, x2, y2, x, y);
            const int w1 = edge(x2, y2, x0, y0, x, y);
            const int w2 = edge(x0, y0, x1, y1, x, y);
            if ((w0 >= 0 && w1 >= 0 && w2 >= 0) || (w0 <= 0 && w1 <= 0 && w2 <= 0)) {
                Plot(x, y, color);
            }
        }
    }
}

void Ear(int tipx, int tipy, int lx, int ly, int rx, int ry) {
    FillTri(tipx, tipy, lx, ly, rx, ry, Rgb565(255, 214, 170));
    const int mx = (tipx + lx + rx) / 3;
    const int my = (tipy + ly + ry) / 3;
    auto inset = [](int v, int m) { return m + (v - m) * 52 / 100; };
    FillTri(inset(tipx, mx), inset(tipy, my), inset(lx, mx), inset(ly, my), inset(rx, mx), inset(ry, my), Rgb565(255, 128, 164));
}

void Capsule(float turns, int length, int radius, uint16_t color) {
    const float ang = -kHalfPi + turns * kTau;
    const float cs = std::cos(ang);
    const float sn = std::sin(ang);
    for (int i = 0; i <= length; ++i) {
        Disc(kCx + static_cast<int>(cs * i), kCy + static_cast<int>(sn * i), radius, color);
    }
}

void TinyHeart(int ox, int oy, uint16_t color) {
    constexpr uint8_t kRows[] = {0x36, 0x7F, 0x7F, 0x3E, 0x1C, 0x08};
    for (int y = 0; y < 6; ++y) {
        for (int x = 0; x < 7; ++x) {
            if ((kRows[y] & (0x40 >> x)) != 0) {
                Plot(ox - 3 + x, oy - 2 + y, color);
            }
        }
    }
}

void Spark(int x, int y, int bri) {
    const uint16_t color = Rgb565(static_cast<uint8_t>(bri), static_cast<uint8_t>(bri), static_cast<uint8_t>(bri * 15 / 16));
    Plot(x, y, color);
    Plot(x - 1, y, color);
    Plot(x + 1, y, color);
    Plot(x, y - 1, color);
    Plot(x, y + 1, color);
    Plot(x - 2, y, color);
    Plot(x + 2, y, color);
    Plot(x, y - 2, color);
    Plot(x, y + 2, color);
}

struct ClockNow {
    float hour;
    float minute;
    float second;
    int wday;
    int month;
    int day;
};

constexpr const char* kWeek[] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};

void DemoDate(int extra_days, int& month, int& day, int& wday) {
    constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    month = 12;
    day = 11;
    wday = (5 + extra_days) % 7;
    while (extra_days > 0) {
        const int room = kDays[month - 1] - day;
        if (extra_days <= room) {
            day += extra_days;
            break;
        }
        extra_days -= room + 1;
        day = 1;
        month = month == 12 ? 1 : month + 1;
    }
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
        now.second = static_cast<float>(local.tm_sec) + static_cast<float>(tv.tv_usec) / 1000000.0f;
        now.minute = static_cast<float>(local.tm_min) + now.second / 60.0f;
        now.hour = static_cast<float>(local.tm_hour % 12) + now.minute / 60.0f;
        now.wday = local.tm_wday;
        now.month = local.tm_mon + 1;
        now.day = local.tm_mday;
        return now;
    }
    const float step = dt_sec > 0.0f ? dt_sec : 0.05f;
    s_demo += step > 0.1f ? 0.1f : step;
    now.second = std::fmod(s_demo, 60.0f);
    now.minute = std::fmod(s_demo / 60.0f, 60.0f);
    now.hour = std::fmod(s_demo / 3600.0f, 12.0f);
    DemoDate(static_cast<int>(s_demo / 86400.0f), now.month, now.day, now.wday);
    return now;
}

constexpr uint8_t kDigit[10][5] = {
    {0x7, 0x5, 0x5, 0x5, 0x7}, {0x2, 0x6, 0x2, 0x2, 0x7}, {0x7, 0x1, 0x7, 0x4, 0x7}, {0x7, 0x1, 0x7, 0x1, 0x7},
    {0x5, 0x5, 0x7, 0x1, 0x1}, {0x7, 0x4, 0x7, 0x1, 0x7}, {0x7, 0x4, 0x7, 0x5, 0x7}, {0x7, 0x1, 0x1, 0x2, 0x2},
    {0x7, 0x5, 0x7, 0x5, 0x7}, {0x7, 0x5, 0x7, 0x1, 0x7},
};

void DrawDigit(int x, int y, int digit, uint16_t color) {
    for (int row = 0; row < 5; ++row) {
        for (int col = 0; col < 3; ++col) {
            if ((kDigit[digit][row] & (0x4 >> col)) == 0) {
                continue;
            }
            Plot(x + col * 2, y + row * 2, color);
            Plot(x + col * 2 + 1, y + row * 2, color);
            Plot(x + col * 2, y + row * 2 + 1, color);
            Plot(x + col * 2 + 1, y + row * 2 + 1, color);
        }
    }
}

constexpr uint8_t kLetter[][5] = {
    {0x2, 0x5, 0x7, 0x5, 0x5}, {0x6, 0x5, 0x5, 0x5, 0x6}, {0x7, 0x4, 0x6, 0x4, 0x7}, {0x7, 0x4, 0x6, 0x4, 0x4},
    {0x5, 0x5, 0x7, 0x5, 0x5}, {0x7, 0x2, 0x2, 0x2, 0x7}, {0x5, 0x7, 0x5, 0x5, 0x5}, {0x6, 0x5, 0x5, 0x5, 0x3},
    {0x7, 0x5, 0x5, 0x5, 0x7}, {0x7, 0x5, 0x6, 0x5, 0x5}, {0x7, 0x4, 0x7, 0x1, 0x7}, {0x7, 0x2, 0x2, 0x2, 0x2},
    {0x5, 0x5, 0x5, 0x5, 0x7}, {0x5, 0x5, 0x5, 0x7, 0x7},
};

int LetterIndex(char ch) {
    const char* alphabet = "ADEFHIMNORSTUW";
    for (int i = 0; alphabet[i] != 0; ++i) {
        if (alphabet[i] == ch) {
            return i;
        }
    }
    return -1;
}

void DrawTiny(int x, int y, const uint8_t rows[5], uint16_t color) {
    for (int row = 0; row < 5; ++row) {
        for (int col = 0; col < 3; ++col) {
            if ((rows[row] & (0x4 >> col)) != 0) {
                Plot(x + col, y + row, color);
            }
        }
    }
}

void DrawTinyText(int x, int y, const char* text, uint16_t color) {
    for (int i = 0; text[i] != 0; ++i) {
        if (text[i] >= '0' && text[i] <= '9') {
            DrawTiny(x, y, kDigit[text[i] - '0'], color);
        } else if (text[i] == '/') {
            constexpr uint8_t kSlash[5] = {0x1, 0x1, 0x2, 0x4, 0x4};
            DrawTiny(x, y, kSlash, color);
        } else {
            const int index = LetterIndex(text[i]);
            if (index >= 0) {
                DrawTiny(x, y, kLetter[index], color);
            }
        }
        x += 4;
    }
}

void DrawFaceNotes(const ClockNow& now) {
    const uint16_t color = Rgb565(255, 220, 206);
    const char* week = kWeek[now.wday];
    DrawTinyText(kCx - 5, kCy - 34, week, color);
    char date[6] = {'0', '0', '/', '0', '0', 0};
    date[0] = static_cast<char>('0' + (now.month / 10) % 10);
    date[1] = static_cast<char>('0' + now.month % 10);
    date[3] = static_cast<char>('0' + (now.day / 10) % 10);
    date[4] = static_cast<char>('0' + now.day % 10);
    DrawTinyText(kCx + 17, kCy - 2, date, color);
}

void DrawHours() {
    const uint16_t color = Rgb565(255, 244, 230);
    for (int i = 0; i < 12; ++i) {
        const float ang = -kHalfPi + i * kTau / 12.0f;
        const int x = kCx + static_cast<int>(std::cos(ang) * 42.0f);
        const int y = kCy + static_cast<int>(std::sin(ang) * 42.0f);
        const int hour = i == 0 ? 12 : i;
        if (hour >= 10) {
            DrawDigit(x - 7, y - 5, hour / 10, color);
            DrawDigit(x + 1, y - 5, hour % 10, color);
        } else {
            DrawDigit(x - 3, y - 5, hour, color);
        }
    }
}

}  // namespace

void clock_frame(float dt_sec) {
    float step = dt_sec > 0.0f ? dt_sec : 0.05f;
    if (step > 0.1f) {
        step = 0.1f;
    }
    s_time += step;
    const ClockNow now = ReadClock(dt_sec);

    display_copy_bg(true);
    for (const Star& star : kStars) {
        const float wave = 0.5f + 0.5f * std::sin(s_time * 2.4f + star.phase);
        Spark(star.x, star.y, static_cast<int>(90 + wave * 165));
    }
    TinyHeart(24, 196, Rgb565(255, 150, 180));
    TinyHeart(210, 188, Rgb565(255, 150, 180));

    Ear(kCx - 26, kCy - 84, kCx - 46, kCy - 50, kCx - 12, kCy - 58);
    Ear(kCx + 26, kCy - 84, kCx + 12, kCy - 58, kCx + 46, kCy - 50);

    const uint16_t ring = Rgb565(255, 214, 170);
    const uint16_t rim = Rgb565(255, 150, 180);
    for (int y = -70; y <= 70; ++y) {
        for (int x = -70; x <= 70; ++x) {
            const int d2 = x * x + y * y;
            if (d2 >= 60 * 60 && d2 <= 68 * 68) {
                Plot(kCx + x, kCy + y, ring);
            } else if (d2 >= 56 * 56 && d2 <= 58 * 58) {
                Plot(kCx + x, kCy + y, rim);
            }
        }
    }
    DrawHours();

    Capsule(now.hour / 12.0f, 30, 5, Rgb565(255, 236, 214));
    Capsule(now.minute / 60.0f, 40, 4, Rgb565(255, 176, 198));
    const float sec_ang = -kHalfPi + now.second / 60.0f * kTau;
    Capsule(now.second / 60.0f, 54, 2, Rgb565(255, 96, 132));
    TinyHeart(kCx + static_cast<int>(std::cos(sec_ang) * 54.0f), kCy + static_cast<int>(std::sin(sec_ang) * 54.0f),
              Rgb565(255, 96, 132));
    Disc(kCx, kCy, 7, Rgb565(255, 244, 230));
    Disc(kCx, kCy, 4, Rgb565(255, 128, 164));

    if (now.wday >= 0 && now.wday < 7) {
        DrawFaceNotes(now);
    }
    display_flush_full();
}
