#pragma once

#include <stdint.h>

enum class LedPattern : uint8_t {
    Off = 0,
    Provision,  // 配网：慢闪
    Photo,      // 传图等待：快闪
};

void status_led_init();
void status_led_set(LedPattern pattern);
void status_led_poll();  // 主循环调用，按当前模式闪烁
