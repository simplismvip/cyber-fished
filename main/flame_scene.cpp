#include "flame_scene.hpp"

#include "campfire_fx.h"
#include "display.hpp"

#include <esp_log.h>

namespace {

constexpr const char* kTag = "flame";
cf_cfg_t s_cfg;
bool s_cfg_ready = false;
uint32_t s_t = 0;
bool s_warned = false;

}  // namespace

void flame_release() {
    cf_release();
    s_t = 0;
}

void flame_frame(float dt_sec) {
    (void)dt_sec;
    if (!cf_acquire()) {
        if (!s_warned) {
            ESP_LOGE(kTag, "热场申请失败");
            s_warned = true;
        }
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
