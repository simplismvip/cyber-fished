#include "shift_scene.hpp"

#include "assets.hpp"
#include "display.hpp"
#include "shift_glyphs.hpp"
#include "wifi_time.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <sys/time.h>

#if defined(ESP_PLATFORM)
#include <nvs.h>
#endif

namespace {

constexpr uint8_t kDefaultDays = 0x1F;  // 周一到周五
constexpr int kOnH = 9;
constexpr int kOnM = 0;
constexpr int kOffH = 18;
constexpr int kOffM = 0;
constexpr int kSegs = 8;
constexpr int kMargin = 24;

bool s_tz = false;
bool s_loaded = false;
uint8_t s_days = kDefaultDays;
uint8_t s_on_h = kOnH;
uint8_t s_on_m = kOnM;
uint8_t s_off_h = kOffH;
uint8_t s_off_m = kOffM;

uint16_t Ink(uint8_t r, uint8_t g, uint8_t b) { return Rgb565(r, g, b); }

void Fill(int x, int y, int w, int h, uint16_t color) {
    uint16_t* fb = display_fb();
    for (int yy = 0; yy < h; ++yy) {
        const int py = y + yy;
        if (static_cast<unsigned>(py) >= kScreenH) {
            continue;
        }
        for (int xx = 0; xx < w; ++xx) {
            const int px = x + xx;
            if (static_cast<unsigned>(px) >= kScreenW) {
                continue;
            }
            fb[py * kScreenW + px] = color;
        }
    }
}

const ShiftGlyph* FindCn(uint32_t cp) {
    for (int i = 0; i < kShiftGlyphCount; ++i) {
        if (kShiftGlyphs[i].cp == cp) {
            return &kShiftGlyphs[i];
        }
    }
    return nullptr;
}

uint32_t NextCp(const char*& s) {
    const auto* p = reinterpret_cast<const uint8_t*>(s);
    if (p[0] == 0) {
        return 0;
    }
    if (p[0] < 0x80) {
        s += 1;
        return p[0];
    }
    if ((p[0] & 0xF0) == 0xE0 && p[1] != 0 && p[2] != 0) {
        const uint32_t cp = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
        s += 3;
        return cp;
    }
    s += 1;
    return 0;
}

int CnWidth(const char* text) {
    int w = 0;
    const char* s = text;
    while (s != nullptr && *s != 0) {
        const uint32_t cp = NextCp(s);
        if (cp < 128) {
            char one[2] = {static_cast<char>(cp), 0};
            w += font_measure(one, 0);
        } else {
            w += 16;
        }
    }
    return w;
}

void DrawCn(int x, int y, const char* text, uint16_t color) {
    const char* s = text;
    while (*s != 0) {
        const uint32_t cp = NextCp(s);
        if (cp < 128) {
            char one[2] = {static_cast<char>(cp), 0};
            font_draw(x, y - 3, one, 0, color);
            x += font_measure(one, 0);
            continue;
        }
        const ShiftGlyph* g = FindCn(cp);
        if (g == nullptr) {
            x += 16;
            continue;
        }
        for (int row = 0; row < 16; ++row) {
            for (int col = 0; col < 16; ++col) {
                if ((g->row[row] & (0x8000 >> col)) == 0) {
                    continue;
                }
                const int px = x + col;
                const int py = y + row;
                if (static_cast<unsigned>(px) < kScreenW && static_cast<unsigned>(py) < kScreenH) {
                    display_fb()[py * kScreenW + px] = color;
                }
            }
        }
        x += 16;
    }
}

int Minutes(uint8_t h, uint8_t m) { return static_cast<int>(h) * 60 + m; }

bool ParseHm(const char* text, uint8_t* h, uint8_t* m) {
    if (text == nullptr || std::strlen(text) != 5 || text[2] != ':') {
        return false;
    }
    if (text[0] < '0' || text[0] > '9' || text[1] < '0' || text[1] > '9' || text[3] < '0' || text[3] > '9' ||
        text[4] < '0' || text[4] > '9') {
        return false;
    }
    const int hh = (text[0] - '0') * 10 + (text[1] - '0');
    const int mm = (text[3] - '0') * 10 + (text[4] - '0');
    if (hh > 23 || mm > 59) {
        return false;
    }
    *h = static_cast<uint8_t>(hh);
    *m = static_cast<uint8_t>(mm);
    return true;
}

bool ValidShift(uint8_t days, uint8_t on_h, uint8_t on_m, uint8_t off_h, uint8_t off_m) {
    if ((days & 0x7F) == 0) {
        return false;
    }
    return Minutes(off_h, off_m) > Minutes(on_h, on_m);
}

void Load() {
    if (s_loaded) {
        return;
    }
    s_loaded = true;
#if defined(ESP_PLATFORM)
    nvs_handle_t handle = 0;
    if (nvs_open("shift", NVS_READONLY, &handle) != ESP_OK) {
        return;
    }
    uint8_t days = kDefaultDays;
    uint8_t on_h = kOnH;
    uint8_t on_m = kOnM;
    uint8_t off_h = kOffH;
    uint8_t off_m = kOffM;
    nvs_get_u8(handle, "days", &days);
    nvs_get_u8(handle, "on_h", &on_h);
    nvs_get_u8(handle, "on_m", &on_m);
    nvs_get_u8(handle, "off_h", &off_h);
    nvs_get_u8(handle, "off_m", &off_m);
    nvs_close(handle);
    days &= 0x7F;
    if (ValidShift(days, on_h, on_m, off_h, off_m)) {
        s_days = days;
        s_on_h = on_h;
        s_on_m = on_m;
        s_off_h = off_h;
        s_off_m = off_m;
    }
#endif
}

void Remember() {
#if defined(ESP_PLATFORM)
    nvs_handle_t handle = 0;
    if (nvs_open("shift", NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    nvs_set_u8(handle, "days", s_days);
    nvs_set_u8(handle, "on_h", s_on_h);
    nvs_set_u8(handle, "on_m", s_on_m);
    nvs_set_u8(handle, "off_h", s_off_h);
    nvs_set_u8(handle, "off_m", s_off_m);
    nvs_commit(handle);
    nvs_close(handle);
#endif
}

int WorkdayBit(int wday) { return (wday + 6) % 7; }

bool IsWorkday(int wday) { return (s_days & (1u << WorkdayBit(wday))) != 0; }

void FormatRemain(char* out, size_t n, int minutes, const char* tail) {
    if (minutes < 0) {
        minutes = 0;
    }
    const int days = minutes / (24 * 60);
    const int hours = (minutes / 60) % 24;
    const int mins = minutes % 60;
    if (days > 0) {
        std::snprintf(out, n, "%d天%d小时", days, hours);
    } else if (hours > 0) {
        std::snprintf(out, n, "%d小时%d分钟后%s", hours, mins, tail);
    } else {
        std::snprintf(out, n, "%d分钟后%s", mins, tail);
    }
}

void DrawBar(int y, float used) {
    if (used < 0) {
        used = 0;
    }
    if (used > 1) {
        used = 1;
    }
    const int x0 = kMargin;
    const int w = kScreenW - kMargin * 2;
    const int h = 12;
    const int gap = 3;
    const int seg_w = (w - gap * (kSegs - 1)) / kSegs;
    int filled = static_cast<int>(used * kSegs + 0.001f);
    if (used >= 1.0f) {
        filled = kSegs;
    }
    const uint16_t orange = Ink(240, 161, 90);
    const uint16_t green = Ink(125, 206, 106);
    const uint16_t blue = Ink(142, 182, 232);
    for (int i = 0; i < kSegs; ++i) {
        uint16_t color = blue;
        if (i < filled) {
            color = orange;
        } else if (i == filled && used > 0.0f && used < 1.0f) {
            color = green;
        }
        Fill(x0 + i * (seg_w + gap), y, seg_w, h, color);
    }
}

void DrawPct(int y, const char* pct, uint16_t color) {
    const int scale = 192;
    const int w = font_measure(pct, 1);
    const int h = font_line_height(pct, 1);
    const int dw = w * scale / 256;
    const int dh = h * scale / 256;
    font_draw_pop(pct, 1, kScreenW - kMargin - dw / 2, y + dh / 2, color, scale, 0);
}

void DrawRow(int y, const char* name, int percent, float used, const char* hint) {
    const uint16_t white = Ink(232, 238, 246);
    font_draw(kMargin, y, name, 0, white);
    char pct[8];
    if (percent < 0) {
        std::snprintf(pct, sizeof(pct), "--");
        DrawPct(y, pct, white);
    } else {
        if (percent > 100) {
            percent = 100;
        }
        std::snprintf(pct, sizeof(pct), "%d%%", percent);
        DrawPct(y, pct, white);
    }
    DrawBar(y + 32, used < 0 ? 0 : used);
    DrawCn(kMargin, y + 52, hint, Ink(213, 222, 234));
}

}  // namespace

void shift_status(uint8_t* days, char* on, int on_len, char* off, int off_len) {
    Load();
    if (days != nullptr) {
        *days = s_days;
    }
    if (on != nullptr && on_len > 0) {
        std::snprintf(on, static_cast<size_t>(on_len), "%02u:%02u", s_on_h, s_on_m);
    }
    if (off != nullptr && off_len > 0) {
        std::snprintf(off, static_cast<size_t>(off_len), "%02u:%02u", s_off_h, s_off_m);
    }
}

bool shift_apply(uint8_t days, const char* on, const char* off) {
    Load();
    uint8_t on_h = 0;
    uint8_t on_m = 0;
    uint8_t off_h = 0;
    uint8_t off_m = 0;
    days &= 0x7F;
    if (!ParseHm(on, &on_h, &on_m) || !ParseHm(off, &off_h, &off_m) ||
        !ValidShift(days, on_h, on_m, off_h, off_m)) {
        return false;
    }
    s_days = days;
    s_on_h = on_h;
    s_on_m = on_m;
    s_off_h = off_h;
    s_off_m = off_m;
    Remember();
    return true;
}

void shift_frame() {
    Load();
    if (!s_tz) {
        setenv("TZ", "CST-8", 1);
        tzset();
        s_tz = true;
    }

    const uint16_t bg = Ink(26, 29, 34);
    uint16_t* fb = display_fb();
    for (int i = 0; i < kScreenW * kScreenH; ++i) {
        fb[i] = bg;
    }

    int day_len_cfg = Minutes(s_off_h, s_off_m) - Minutes(s_on_h, s_on_m);
    if (day_len_cfg < 0) {
        day_len_cfg = 0;
    }
    if (day_len_cfg > 24 * 60) {
        day_len_cfg = 24 * 60;
    }
    char day_label[16] = {};
    if (day_len_cfg % 60 == 0) {
        std::snprintf(day_label, sizeof(day_label), "%dh", day_len_cfg / 60);
    } else {
        std::snprintf(day_label, sizeof(day_label), "%dh%d", day_len_cfg / 60, day_len_cfg % 60);
    }
    int work_days = 0;
    for (int bit = 0; bit < 7; ++bit) {
        if ((s_days & (1u << bit)) != 0) {
            ++work_days;
        }
    }
    if (work_days > 7) {
        work_days = 7;
    }
    char week_label[8] = {};
    std::snprintf(week_label, sizeof(week_label), "%dd", work_days);

    if (!time_valid()) {
        DrawRow(26, day_label, -1, 0, "--");
        DrawRow(114, week_label, -1, 0, "--");
        const char* status = "未对时";
        DrawCn((kScreenW - CnWidth(status)) / 2, 200, status, Ink(142, 224, 138));
        display_flush_full();
        return;
    }

    timeval tv{};
    gettimeofday(&tv, nullptr);
    tm local{};
    localtime_r(&tv.tv_sec, &local);
    const int now_min = local.tm_hour * 60 + local.tm_min;
    const int on_min = Minutes(s_on_h, s_on_m);
    const int off_min = Minutes(s_off_h, s_off_m);
    const int day_len = off_min - on_min;
    const bool work_today = IsWorkday(local.tm_wday);

    int day_pct = 0;
    float day_used = 0;
    char day_hint[48] = {};
    const char* status = "休息中";
    if (!work_today) {
        std::snprintf(day_hint, sizeof(day_hint), "今日休息");
    } else if (now_min < on_min) {
        FormatRemain(day_hint, sizeof(day_hint), on_min - now_min, "上班");
        status = "未上班";
    } else if (now_min >= off_min) {
        day_pct = 100;
        day_used = 1;
        std::snprintf(day_hint, sizeof(day_hint), "今日已下班");
        status = "已下班";
    } else {
        const int passed = now_min - on_min;
        day_used = static_cast<float>(passed) / static_cast<float>(day_len);
        day_pct = static_cast<int>(day_used * 100.0f + 0.5f);
        FormatRemain(day_hint, sizeof(day_hint), off_min - now_min, "下班");
        status = "工作中";
    }

    const int from_mon = WorkdayBit(local.tm_wday);
    int week_total = 0;
    int week_passed = 0;
    int last_bit = -1;
    for (int bit = 0; bit < 7; ++bit) {
        if ((s_days & (1u << bit)) == 0) {
            continue;
        }
        week_total += day_len;
        last_bit = bit;
        if (bit < from_mon) {
            week_passed += day_len;
        } else if (bit == from_mon) {
            if (now_min >= off_min) {
                week_passed += day_len;
            } else if (now_min > on_min) {
                week_passed += now_min - on_min;
            }
        }
    }
    float week_used = week_total > 0 ? static_cast<float>(week_passed) / static_cast<float>(week_total) : 0;
    int week_pct = static_cast<int>(week_used * 100.0f + 0.5f);
    char week_hint[48] = {};
    if (last_bit < 0 || from_mon > last_bit || (from_mon == last_bit && now_min >= off_min)) {
        week_used = 1;
        week_pct = 100;
        std::snprintf(week_hint, sizeof(week_hint), "本周已结束");
    } else {
        const int days_left = last_bit - from_mon;
        int minutes = 0;
        if (days_left == 0) {
            minutes = off_min - now_min;
            if (minutes < 0) {
                minutes = 0;
            }
        } else {
            minutes = (24 * 60 - now_min) + (days_left - 1) * 24 * 60 + off_min;
        }
        FormatRemain(week_hint, sizeof(week_hint), minutes, "休息");
    }

    DrawRow(26, day_label, day_pct, day_used, day_hint);
    DrawRow(114, week_label, week_pct, week_used, week_hint);
    DrawCn((kScreenW - CnWidth(status)) / 2, 200, status, Ink(142, 224, 138));
    display_flush_full();
}
