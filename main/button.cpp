#include "button.hpp"

#include "board_config.h"

#include <esp_log.h>
#include <esp_timer.h>

#include <driver/gpio.h>

namespace {

bool s_down = false;
bool s_long_sent = false;
int64_t s_down_at = 0;
int64_t s_arm_at = 0;

}  // namespace

void button_init() {
    const gpio_num_t pin = static_cast<gpio_num_t>(BOARD_BOOT_GPIO);
    // GPIO9 是启动脚，复位后可能还被 hold 住，外部按键就拉不动。
    gpio_hold_dis(pin);
    gpio_reset_pin(pin);
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << BOARD_BOOT_GPIO;
    io.mode = GPIO_MODE_INPUT;
    io.pull_up_en = GPIO_PULLUP_ENABLE;
    io.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io.intr_type = GPIO_INTR_DISABLE;
    gpio_config(&io);
    s_arm_at = esp_timer_get_time() + 300000;
    ESP_LOGI("button", "GPIO%d level %d (1=released)", BOARD_BOOT_GPIO, gpio_get_level(pin));
}

ButtonEvent button_poll() {
    const bool down = gpio_get_level(static_cast<gpio_num_t>(BOARD_BOOT_GPIO)) == 0;
    const int64_t now = esp_timer_get_time();
    if (now < s_arm_at) {
        s_down = down;
        return ButtonEvent::None;
    }

    ButtonEvent ev = ButtonEvent::None;
    if (down && !s_down) {
        s_down_at = now;
        s_long_sent = false;
    }
    if (down && !s_long_sent && now - s_down_at >= BOARD_BOOT_LONG_US) {
        s_long_sent = true;
        ev = ButtonEvent::Long;
    }
    if (!down && s_down && !s_long_sent && now - s_down_at >= 40000) {
        ev = ButtonEvent::Short;
    }
    s_down = down;
    return ev;
}
