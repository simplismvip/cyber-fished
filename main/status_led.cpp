#include "status_led.hpp"

#include "board_config.h"

#include <driver/gpio.h>
#include <esp_timer.h>

namespace {

LedPattern s_pattern = LedPattern::Off;
bool s_level_on = false;
int64_t s_next_toggle_us = 0;

constexpr int64_t kProvisionHalfUs = 500000;  // 1Hz 占空 50%
constexpr int64_t kPhotoHalfUs = 120000;      // ~4Hz

void ApplyRaw(bool on) {
    const int level = on ? BOARD_LED_ACTIVE_LEVEL : (1 - BOARD_LED_ACTIVE_LEVEL);
    gpio_set_level(static_cast<gpio_num_t>(BOARD_LED_GPIO), level);
}

int64_t HalfPeriodUs(LedPattern p) {
    switch (p) {
        case LedPattern::Provision:
            return kProvisionHalfUs;
        case LedPattern::Photo:
            return kPhotoHalfUs;
        case LedPattern::Off:
        default:
            return 0;
    }
}

}  // namespace

void status_led_init() {
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << BOARD_LED_GPIO;
    io.mode = GPIO_MODE_OUTPUT;
    io.pull_up_en = GPIO_PULLUP_DISABLE;
    io.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io.intr_type = GPIO_INTR_DISABLE;
    gpio_config(&io);
    s_pattern = LedPattern::Off;
    s_level_on = false;
    ApplyRaw(false);
    s_next_toggle_us = 0;
}

void status_led_set(LedPattern pattern) {
    if (pattern == s_pattern) {
        return;
    }
    s_pattern = pattern;
    s_level_on = false;
    ApplyRaw(false);
    s_next_toggle_us = esp_timer_get_time();
}

void status_led_poll() {
    if (s_pattern == LedPattern::Off) {
        return;
    }
    const int64_t now = esp_timer_get_time();
    if (now < s_next_toggle_us) {
        return;
    }
    s_level_on = !s_level_on;
    ApplyRaw(s_level_on);
    s_next_toggle_us = now + HalfPeriodUs(s_pattern);
}
