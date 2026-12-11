#include "info_scene.hpp"

#include "aht20.hpp"
#include "assets.hpp"
#include "display.hpp"
#include "wifi_time.hpp"

#include <cstdio>
#include <cstring>
#include <ctime>

namespace {

void Center(int y, const char* text, int size, uint16_t color) {
    const int w = font_measure(text, size);
    font_draw((kScreenW - w) / 2, y, text, size, color);
}

}  // namespace

void info_frame(bool force) {
    char clock[8] = "--:--";
    char date[16] = "";
    char status[16] = "";
    if (time_valid()) {
        const time_t now = time(nullptr);
        struct tm tm_now = {};
        localtime_r(&now, &tm_now);
        strftime(clock, sizeof(clock), "%H:%M", &tm_now);
        strftime(date, sizeof(date), "%Y-%m-%d", &tm_now);
    } else if (wifi_connected()) {
        std::snprintf(status, sizeof(status), "对时中");
    } else {
        std::snprintf(status, sizeof(status), "未联网");
    }

    char temp[24];
    char humid[16];
    if (aht20_ready()) {
        std::snprintf(temp, sizeof(temp), "%.1f°C", aht20_temp_c());
        std::snprintf(humid, sizeof(humid), "%.0f%%", aht20_humidity());
    } else {
        std::snprintf(temp, sizeof(temp), "--");
        std::snprintf(humid, sizeof(humid), "--");
    }

    char sig[96];
    std::snprintf(sig, sizeof(sig), "%s|%s|%s|%s|%s", clock, date, status, temp, humid);
    static char last[96] = {};
    if (!force && std::strcmp(sig, last) == 0) {
        return;
    }
    std::snprintf(last, sizeof(last), "%s", sig);

    display_copy_bg(true);
    const uint16_t white = Rgb565(245, 248, 252);
    const uint16_t label = Rgb565(170, 214, 226);

    Center(8, "时间", 0, label);
    Center(30, clock, 2, white);
    if (date[0] != '\0') {
        Center(100, date, 1, white);
    } else if (status[0] != '\0') {
        Center(108, status, 0, label);
    }

    font_draw(16, 148, "温度", 0, label);
    font_draw(96, 140, temp, 1, white);
    font_draw(16, 184, "湿度", 0, label);
    font_draw(96, 176, humid, 1, white);
    Center(214, "短按 BOOT 切换", 0, label);
    display_flush_full();
}
