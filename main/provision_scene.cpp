#include "provision_scene.hpp"

#include "assets.hpp"
#include "display.hpp"
#include "wifi_provision.hpp"

#include <cstdio>
#include <cstring>

namespace {

void Center(int y, const char* text, int size, uint16_t color) {
    const int w = font_measure(text, size);
    font_draw((kScreenW - w) / 2, y, text, size, color);
}

}  // namespace

void provision_frame(bool entered) {
    const ProvState state = wifi_provision_state();
    const char* ap_ssid = wifi_provision_ap_ssid();

    static ProvState last_state = ProvState::Idle;
    static char last_ssid[33] = {};
    if (!entered && state == last_state && std::strcmp(ap_ssid, last_ssid) == 0) {
        return;
    }
    last_state = state;
    std::snprintf(last_ssid, sizeof(last_ssid), "%s", ap_ssid);

    display_copy_bg(true);
    const uint16_t white = Rgb565(245, 248, 252);
    const uint16_t label = Rgb565(170, 214, 226);

    if (state == ProvState::Saving || state == ProvState::Rebooting) {
        Center(90, "配网成功", 1, white);
        Center(140, "重启中…", 0, label);
    } else if (state == ProvState::Portal) {
        char line1[48];
        std::snprintf(line1, sizeof(line1), "连 %s", ap_ssid);
        Center(72, line1, 0, white);
        Center(120, "打开 192.168.4.1", 0, white);
        Center(180, "短按取消", 0, label);
    } else {
        Center(40, "配网", 2, white);
        Center(120, "长按开始", 0, label);
        Center(180, "短按切换", 0, label);
    }

    display_flush_full();
}

bool provision_handle_short() {
    const ProvState state = wifi_provision_state();
    if (state == ProvState::Portal) {
        wifi_provision_stop();
        return true;
    }
    // 保存/重启中吞掉短按：避免打断 NVS 写入，或把已经排好的重启撤销掉。
    // 原来的实现把 Saving 也算作可取消，会和 httpd 任务里的写入竞争。
    if (state == ProvState::Saving || state == ProvState::Rebooting) {
        return true;
    }
    return false;
}

bool provision_handle_long() {
    wifi_provision_start();
    return true;
}