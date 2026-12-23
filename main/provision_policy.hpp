#pragma once

#include <stdint.h>

constexpr uint8_t kProvisionSceneId = 16;

struct ProvisionBoot {
    uint8_t scene = 0;
    bool start_portal = false;
};

enum class LongPressAction : uint8_t { EnterProvision };
enum class ShortPressAction : uint8_t { CancelPortal, NextScene };

// 没账号也能正常用，开机不自动开热点。有账号且上次停在配网页时，回到鱼缸。
inline ProvisionBoot provision_boot(uint8_t saved_scene, bool has_credentials) {
    ProvisionBoot out;
    out.scene = saved_scene;
    out.start_portal = false;
    if (has_credentials && saved_scene == kProvisionSceneId) {
        out.scene = 0;
    }
    return out;
}

inline bool provision_auto_portal_on_sta_fail() { return false; }

inline LongPressAction provision_long_press(uint8_t) { return LongPressAction::EnterProvision; }

inline ShortPressAction provision_short_press(uint8_t scene, bool portal_up) {
    if (scene == kProvisionSceneId && portal_up) {
        return ShortPressAction::CancelPortal;
    }
    return ShortPressAction::NextScene;
}
