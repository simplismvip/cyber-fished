#include "provision_scene.hpp"

#include "assets.hpp"
#include "display.hpp"
#include "wifi_provision.hpp"
#include "wifi_time.hpp"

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
    const bool failed = wifi_provision_last_failed();
    char ip[16] = {};
    if (state == ProvState::Idle) {
        wifi_ip(ip, sizeof(ip));
    }

    static ProvState last_state = ProvState::Idle;
    static bool last_failed = false;
    static char last_ssid[33] = {};
    static char last_ip[16] = {};
    if (!entered && state == last_state && failed == last_failed &&
        std::strcmp(ap_ssid, last_ssid) == 0 && std::strcmp(ip, last_ip) == 0) {
        return;
    }
    last_state = state;
    last_failed = failed;
    std::snprintf(last_ssid, sizeof(last_ssid), "%s", ap_ssid);
    std::snprintf(last_ip, sizeof(last_ip), "%s", ip);

    display_copy_bg(true);
    const uint16_t white = Rgb565(245, 248, 252);
    const uint16_t label = Rgb565(170, 214, 226);
    const uint16_t warn = Rgb565(255, 176, 120);

    if (state == ProvState::Scanning) {
        Center(90, "正在扫描…", 1, white);
        Center(140, "请稍候", 0, label);
    } else if (state == ProvState::Connecting) {
        Center(90, "正在连接…", 1, white);
        Center(140, "请稍候", 0, label);
    } else if (state == ProvState::Rebooting) {
        // 只有试连成功、凭证已经落盘才会走到这里。
        Center(90, "配网成功", 1, white);
        Center(140, "重启中…", 0, label);
    } else if (state == ProvState::Portal) {
        char line1[48];
        std::snprintf(line1, sizeof(line1), "连 %s", ap_ssid);
        Center(72, line1, 0, white);
        Center(120, "打开 192.168.4.1", 0, white);
        if (failed) {
            Center(150, "连接失败，请重试", 0, warn);
        }
        Center(180, "短按取消", 0, label);
    } else if (ip[0] != '\0') {
        const int ip_size = font_measure(ip, 1) <= 216 ? 1 : 0;
        Center(40, "浏览器打开", 0, label);
        Center(78, ip, ip_size, white);
        Center(132, "连同一 Wi-Fi", 0, label);
        Center(180, "长按重新配网", 0, label);
    } else {
        Center(48, "配网", 2, white);
        Center(128, "未联网", 0, label);
        Center(176, "任意画面长按配网", 0, label);
    }

    display_flush_full();
}

bool provision_handle_short() {
    const ProvState state = wifi_provision_state();
    if (state == ProvState::Portal) {
        wifi_provision_stop();
        return true;
    }
    // 扫描/试连/重启中吞掉短按：避免打断 NVS 写入，或把已经排好的重启撤销掉。
    if (state == ProvState::Scanning || state == ProvState::Connecting ||
        state == ProvState::Rebooting) {
        return true;
    }
    return false;
}

bool provision_handle_long() {
    wifi_provision_start();
    return true;
}
