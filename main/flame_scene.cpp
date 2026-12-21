#include "flame_scene.hpp"

#include "campfire_fx.h"
#include "display.hpp"

#include <nvs.h>

#include <esp_heap_caps.h>
#include <esp_log.h>

#include <atomic>
#include <cstring>

namespace {

constexpr const char* kTag = "flame";
constexpr uint32_t kDefaultInk = 0x00FF1E00u;
cf_cfg_t s_cfg;
bool s_cfg_ready = false;
uint32_t s_t = 0;
bool s_warned = false;
std::atomic<uint32_t> s_ink{kDefaultInk};
std::atomic<bool> s_ready{false};

void Remember(uint32_t ink) {
    nvs_handle_t handle = 0;
    if (nvs_open("flame", NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    nvs_set_u32(handle, "ink", ink);
    nvs_commit(handle);
    nvs_close(handle);
}

void Ensure() {
    if (s_ready.load()) {
        return;
    }
    uint32_t ink = kDefaultInk;
    nvs_handle_t handle = 0;
    if (nvs_open("flame", NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u32(handle, "ink", &ink);
        nvs_close(handle);
    }
    s_ink.store(ink);
    cf_set_color(static_cast<uint8_t>((ink >> 16) & 0xFF), static_cast<uint8_t>((ink >> 8) & 0xFF),
                 static_cast<uint8_t>(ink & 0xFF));
    s_ready.store(true);
}

}  // namespace

void flame_release() {
    cf_release();
    s_t = 0;
}

void flame_color(uint8_t* r, uint8_t* g, uint8_t* b) {
    Ensure();
    const uint32_t ink = s_ink.load();
    *r = static_cast<uint8_t>((ink >> 16) & 0xFF);
    *g = static_cast<uint8_t>((ink >> 8) & 0xFF);
    *b = static_cast<uint8_t>(ink & 0xFF);
}

void flame_apply(uint8_t r, uint8_t g, uint8_t b) {
    Ensure();
    const uint32_t ink = (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
    s_ink.store(ink);
    cf_set_color(r, g, b);
    Remember(ink);
}

void flame_frame(float dt_sec) {
    (void)dt_sec;
    Ensure();
    if (!cf_acquire()) {
        if (!s_warned) {
            ESP_LOGE(kTag, "热场申请失败 free=%u largest=%u",
                     static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                     static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)));
            s_warned = true;
        }
        std::memset(display_fb(), 0, kScreenW * kScreenH * sizeof(uint16_t));
        display_flush_full();
        return;
    }
    s_warned = false;
    if (!s_cfg_ready) {
        cf_default_cfg(&s_cfg);
        s_cfg_ready = true;
    }
    cf_step(s_t, &s_cfg);
    cf_render(s_t, &s_cfg, display_fb());
    display_flush_full();
    s_t++;
}
