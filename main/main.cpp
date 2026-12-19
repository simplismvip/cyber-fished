#include "board_config.h"
#include "aht20.hpp"
#include "assets.hpp"
#include "blit.hpp"
#include "button.hpp"
#include "display.hpp"
#include "info_scene.hpp"
#include "tank.hpp"
#include "tank_care.hpp"
#include "bars_scene.hpp"
#include "mic.hpp"
#include "clock_scene.hpp"
#include "count_scene.hpp"
#include "photo_scene.hpp"
#include "provision_scene.hpp"
#include "status_led.hpp"
#include "wifi_provision.hpp"
#include "flame_scene.hpp"
#include "firefly_scene.hpp"
#include "moon_scene.hpp"
#include "petal_scene.hpp"
#include "dandelion_scene.hpp"
#include "firework_scene.hpp"
#include "solar_scene.hpp"
#include "tree_scene.hpp"
#include "rain_scene.hpp"
#include "warp_scene.hpp"
#include "laser_scene.hpp"
#include "aurora_scene.hpp"
#include "plasma_scene.hpp"
#include "flower_scene.hpp"
#include "mochi_scene.hpp"
#include "pendulum_scene.hpp"
#include "pet_http.hpp"
#include "wifi_time.hpp"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <nvs.h>
#include <nvs_flash.h>

#include <driver/gpio.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace {

constexpr const char* kTag = "app";
// 临时巡检：上电自动轮切场景并打帧率；测完改 0 再烧正式固件。
#define SCENE_BENCH 0
constexpr uint8_t kPhoto = 15;
constexpr uint8_t kProvision = 16;
// 17 起是后加的场景。配网编号保持 16，避免已写入 NVS 的场景号错位。
constexpr uint8_t kSceneCount = 25;

// 有凭证但连不上时，等这么久就自动开热点。多半是密码填错了，
// 没有这条兜底的话设备会一直安静地重连，用户完全看不出出了什么问题。
constexpr int64_t kStaGiveupUs = 20LL * 1000000LL;

const char* SceneName(uint8_t scene) {
    switch (scene) {
        case 0:
            return "tank";
        case 1:
            return "info";
        case 2:
            return "tree";
        case 3:
            return "bars";
        case 4:
            return "flame";
        case 5:
            return "solar";
        case 6:
            return "firework";
        case 7:
            return "firefly";
        case 8:
            return "moon";
        case 9:
            return "dandelion";
        case 10:
            return "petal";
        case 11:
            return "clock";
        case 13:
            return "cheer";
        case 14:
            return "cheer";
        case 15:
            return "photo";
        case 16:
            return "provision";
        case 17:
            return "rain";
        case 18:
            return "warp";
        case 19:
            return "laser";
        case 20:
            return "aurora";
        case 21:
            return "plasma";
        case 22:
            return "flower";
        case 23:
            return "mochi";
        case 24:
            return "pendulum";
        default:
            return "?";
    }
}

uint8_t NextScene(uint8_t cur) {
    // 照片之后接新场景，配网留在轮播最后。
    constexpr uint8_t kCycle[] = {
        0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 13, 15, 17, 18, 19, 20, 21, 22, 23, 24, 16,
    };
    constexpr int n = static_cast<int>(sizeof(kCycle));
    for (int i = 0; i < n; ++i) {
        if (kCycle[i] == cur) {
            return kCycle[(i + 1) % n];
        }
    }
    return 0;
}

uint8_t LoadScene() {
    nvs_handle_t handle = 0;
    uint8_t scene = 0;
    if (nvs_open("fish", NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u8(handle, "scene", &scene);
        nvs_close(handle);
    }
    return scene >= kSceneCount ? 0 : scene;
}

void SaveScene(uint8_t scene) {
    nvs_handle_t handle = 0;
    if (nvs_open("fish", NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    nvs_set_u8(handle, "scene", scene);
    nvs_commit(handle);
    nvs_close(handle);
}

}  // namespace

extern "C" void app_main(void) {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "nvs: %s", esp_err_to_name(err));
    }

    if (!display_init()) {
        ESP_LOGE(kTag, "屏幕初始化失败");
        return;
    }
    blit_init();
    assets_init();
    aht20_init();
    button_init();
    status_led_init();
    tank_init();

#if SCENE_BENCH
    uint8_t scene = 0;
    ESP_LOGW(kTag, "SCENE_BENCH on: auto-cycle %u scenes", static_cast<unsigned>(kSceneCount));
#else
    uint8_t scene = LoadScene();
    // 12 是已去掉的爱心，14 是并进庆祝的生日。编号留空，避免后面的场景号错位。
    if (scene == 12 || scene == 14) {
        scene = 13;
        SaveScene(scene);
    }
    // 配网成功后场景号仍是 16，下次开机又停在「配网」。已经有凭证就回鱼缸。
    if (scene == kProvision && wifi_has_credentials()) {
        scene = 0;
        SaveScene(scene);
    }
    ESP_LOGI(kTag, "boot scene %s (%u)", SceneName(scene), static_cast<unsigned>(scene));
#endif
    bool entered = true;
    // 帧缓冲先分配，再开 Wi-Fi，避免堆被协议栈切碎。
    wifi_start();
#if !SCENE_BENCH
    // 尚无凭证时自动开 SoftAP，避免手机连到已关闭的缓存热点。
    const bool have_creds = wifi_has_credentials();
    if (!have_creds) {
        scene = kProvision;
        SaveScene(scene);
        wifi_provision_start();
        ESP_LOGW(kTag, "无 Wi-Fi 凭证，已开 SoftAP，请连接后打开 192.168.4.1");
    }
    const int64_t sta_deadline = esp_timer_get_time() + kStaGiveupUs;
    // 本次开机只自动开一次热点。用户取消配网后不再反复拉起，免得变成死循环。
    bool portal_opened = !have_creds;
#endif

    int64_t last = esp_timer_get_time();
#if SCENE_BENCH
    int64_t bench_scene_at = last;
    int64_t fps_window_at = last;
    int fps_frames = 0;
    int fps_max_ms = 0;
    int fps_sum_ms = 0;
    bool bench_done = false;
#endif
    while (true) {
        const int64_t frame_start = esp_timer_get_time();
        float dt = static_cast<float>(frame_start - last) / 1000000.0f;
        last = frame_start;
        if (dt < 0) {
            dt = 0;
        }

        aht20_poll();
        pet_http_poll();
        if (scene != kPhoto && photo_waiting()) {
            photo_cancel();
        }
        {
            const ProvState prov = wifi_provision_state();
            if (scene == kPhoto && photo_waiting()) {
                status_led_set(LedPattern::Photo);
            } else if (prov == ProvState::Portal || prov == ProvState::Saving ||
                       prov == ProvState::Rebooting) {
                status_led_set(LedPattern::Provision);
            } else {
                status_led_set(LedPattern::Off);
            }
            status_led_poll();
        }
        ButtonEvent ev = button_poll();
#if SCENE_BENCH
        if (!bench_done && frame_start - bench_scene_at >= 6000000) {
            ev = ButtonEvent::Short;
            bench_scene_at = frame_start;
        }
#endif
        if (ev != ButtonEvent::None) {
            ESP_LOGI(kTag, "button %s scene %s gpio9=%d",
                     ev == ButtonEvent::Long ? "long" : "short", SceneName(scene),
                     gpio_get_level(static_cast<gpio_num_t>(BOARD_BOOT_GPIO)));
        }
        if (ev == ButtonEvent::Short) {
            // 传图等待中短按 = 取消本次等待。按键必须在这里吞掉，
            // 否则会继续往下走到场景切换，用户按「取消」却被踢到下一个场景。
            const bool consumed = scene == kPhoto && photo_waiting();
            if (consumed) {
                photo_cancel();
                ESP_LOGI(kTag, "photo wait cancelled");
            }
#if SCENE_BENCH
            if (fps_frames > 0) {
                const float secs =
                    static_cast<float>(frame_start - fps_window_at) / 1000000.0f;
                const float fps = secs > 0 ? fps_frames / secs : 0;
                ESP_LOGI(kTag, "bench %s: %.1f fps, avg %dms, max %dms, free %u",
                         SceneName(scene), fps, fps_sum_ms / fps_frames, fps_max_ms,
                         static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
                fps_frames = 0;
                fps_max_ms = 0;
                fps_sum_ms = 0;
                fps_window_at = frame_start;
            }
            if (scene + 1 >= kSceneCount) {
                bench_done = true;
                ESP_LOGW(kTag, "SCENE_BENCH done");
            }
            scene = static_cast<uint8_t>((scene + 1) % kSceneCount);
            entered = true;
            ESP_LOGI(kTag, "scene %s", SceneName(scene));
#else
            if (consumed) {
                entered = true;
            } else if (scene == kProvision && provision_handle_short()) {
                entered = true;
            } else {
                scene = NextScene(scene);
                SaveScene(scene);
                entered = true;
                ESP_LOGI(kTag, "scene %s", SceneName(scene));
            }
#endif
        } else if (ev == ButtonEvent::Long && scene == 0) {
            tank_feed();
        } else if (ev == ButtonEvent::Long && scene == kPhoto) {
            photo_begin_wait();
        } else if (ev == ButtonEvent::Long && scene == kProvision) {
            provision_handle_long();
            entered = true;
        }

#if !SCENE_BENCH
        // 凭证存在却一直连不上：多半是密码错了。等一会儿自动开热点让用户重配，
        // 否则设备会一直安静地重连，用户看不出出了什么问题。
        if (!portal_opened && esp_timer_get_time() >= sta_deadline && !wifi_connected()) {
            portal_opened = true;
            scene = kProvision;
            SaveScene(scene);
            entered = true;
            wifi_provision_start();
            ESP_LOGW(kTag, "STA 长时间连不上，已开 SoftAP，请重新配置 Wi-Fi");
        }
#endif

        if (scene != 2) {
            tree_release();
        }
        if (scene != 0 && scene != 3 && scene != 23) {
            mic_release();
        }
        if (scene != 4) {
            flame_release();
        }
        if (scene != 6) {
            firework_release();
        }
        if (scene != 13 && scene != 14) {
            count_release();
        }
        if (scene != kPhoto) {
            photo_release();
        }
        desk_note_scene(scene);
        mochi_live(dt, scene == 23, scene == 23 && entered);
        if (scene == 0) {
            if (entered) {
                mic_on_enter();
            }
            mic_poll(dt);
        }
        tank_care_poll(dt);
        if (scene == 0) {
            tank_frame(dt, entered);
        } else if (scene == 1) {
            info_frame(entered);
        } else if (scene == 2) {
            tree_frame(dt);
        } else if (scene == 3) {
            bars_frame(dt, entered);
        } else if (scene == 4) {
            flame_frame(dt);
        } else if (scene == 5) {
            solar_frame(dt);
        } else if (scene == 6) {
            firework_frame(dt);
        } else if (scene == 7) {
            firefly_frame(dt);
        } else if (scene == 8) {
            moon_frame(dt);
        } else if (scene == 9) {
            dandelion_frame(dt);
        } else if (scene == 10) {
            petal_frame(dt);
        } else if (scene == 11) {
            clock_frame(dt);
        } else if (scene == 13 || scene == 14) {
            count_year_frame(dt, entered);
        } else if (scene == kPhoto) {
            if (entered) {
                photo_on_enter();
            }
            photo_frame(dt);
        } else if (scene == kProvision) {
            provision_frame(entered);
        } else if (scene == 17) {
            rain_frame(dt);
        } else if (scene == 18) {
            warp_frame(dt);
        } else if (scene == 19) {
            laser_frame(dt);
        } else if (scene == 20) {
            aurora_frame(dt);
        } else if (scene == 21) {
            plasma_frame(dt);
        } else if (scene == 22) {
            flower_frame(dt);
        } else if (scene == 23) {
            mochi_frame(dt, entered);
        } else if (scene == 24) {
            pendulum_frame(dt);
        }
        entered = false;
        tank_care_flush();

        const int spent_ms = static_cast<int>((esp_timer_get_time() - frame_start) / 1000);
#if SCENE_BENCH
        ++fps_frames;
        fps_sum_ms += spent_ms;
        if (spent_ms > fps_max_ms) {
            fps_max_ms = spent_ms;
        }
        if (frame_start - fps_window_at >= 2000000) {
            const float secs =
                static_cast<float>(frame_start - fps_window_at) / 1000000.0f;
            const float fps = secs > 0 ? fps_frames / secs : 0;
            ESP_LOGI(kTag, "bench %s: %.1f fps, avg %dms, max %dms, free %u",
                     SceneName(scene), fps, fps_frames ? fps_sum_ms / fps_frames : 0, fps_max_ms,
                     static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
            fps_frames = 0;
            fps_max_ms = 0;
            fps_sum_ms = 0;
            fps_window_at = frame_start;
        }
#endif
        int remain = 50 - spent_ms;
        if (remain < 1) {
            remain = 1;
        }
        vTaskDelay(pdMS_TO_TICKS(remain));
    }
}
