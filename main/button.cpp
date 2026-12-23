#include "button.hpp"

#include "board_config.h"
#include "button_logic.hpp"

#include <esp_log.h>
#include <esp_timer.h>

#include <driver/gpio.h>

#include <freertos/FreeRTOS.h>

namespace {

constexpr int64_t kSampleUs = 10000;
constexpr int kQueue = 4;

ButtonLogic s_logic;
ButtonEvent s_queue[kQueue];
int s_head = 0;
int s_count = 0;
portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
esp_timer_handle_t s_timer = nullptr;

void Push(ButtonEvent ev) {
    if (ev == ButtonEvent::None || s_count >= kQueue) {
        return;
    }
    s_queue[(s_head + s_count) % kQueue] = ev;
    ++s_count;
}

ButtonEvent Pop() {
    if (s_count == 0) {
        return ButtonEvent::None;
    }
    const ButtonEvent ev = s_queue[s_head];
    s_head = (s_head + 1) % kQueue;
    --s_count;
    return ev;
}

void Sample() {
    const bool down = gpio_get_level(static_cast<gpio_num_t>(BOARD_BOOT_GPIO)) == 0;
    const int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&s_mux);
    Push(s_logic.Feed(down, now));
    portEXIT_CRITICAL(&s_mux);
}

void OnSample(void*) { Sample(); }

}  // namespace

void button_flush() {
    portENTER_CRITICAL(&s_mux);
    s_head = 0;
    s_count = 0;
    portEXIT_CRITICAL(&s_mux);
}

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
    s_logic.Arm(esp_timer_get_time() + 300000);
    ESP_LOGI("button", "GPIO%d level %d (1=released)", BOARD_BOOT_GPIO, gpio_get_level(pin));

    const esp_timer_create_args_t args = {
        .callback = &OnSample,
        .arg = nullptr,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "button",
        .skip_unhandled_events = true,
    };
    if (esp_timer_create(&args, &s_timer) == ESP_OK) {
        esp_timer_start_periodic(s_timer, kSampleUs);
    } else {
        ESP_LOGW("button", "采样定时器创建失败，退回按帧读取");
    }
}

ButtonEvent button_poll() {
    Sample();
    portENTER_CRITICAL(&s_mux);
    const ButtonEvent ev = Pop();
    portEXIT_CRITICAL(&s_mux);
    return ev;
}
