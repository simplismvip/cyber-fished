#pragma once

#include "button.hpp"

#include <stdint.h>

// 按键状态机。采样间隔由调用方决定，和画面帧率无关。
struct ButtonLogic {
    bool down = false;
    bool long_sent = false;
    int64_t down_at = 0;
    int64_t arm_at = 0;

    void Arm(int64_t arm_at_us) { arm_at = arm_at_us; }

    ButtonEvent Feed(bool pressed, int64_t now_us) {
        if (now_us < arm_at) {
            down = pressed;
            return ButtonEvent::None;
        }

        ButtonEvent ev = ButtonEvent::None;
        if (pressed && !down) {
            down_at = now_us;
            long_sent = false;
        }
        if (pressed && !long_sent && now_us - down_at >= 800000) {
            long_sent = true;
            ev = ButtonEvent::Long;
        }
        if (!pressed && down && !long_sent && now_us - down_at >= 40000) {
            ev = ButtonEvent::Short;
        }
        down = pressed;
        return ev;
    }
};
