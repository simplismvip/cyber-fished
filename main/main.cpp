#include "aht20.hpp"
#include "assets.hpp"
#include "blit.hpp"
#include "button.hpp"
#include "display.hpp"
#include "info_scene.hpp"
#include "tank.hpp"
#include "bars_scene.hpp"
#include "clock_scene.hpp"
#include "count_scene.hpp"
#include "photo_scene.hpp"
#include "provision_scene.hpp"
#include "flame_scene.hpp"
#include "firefly_scene.hpp"
#include "heart_scene.hpp"
#include "moon_scene.hpp"
#include "petal_scene.hpp"
#include "rose_scene.hpp"
#include "firework_scene.hpp"
#include "solar_scene.hpp"
#include "tree_scene.hpp"
#include "wifi_time.hpp"

#include <esp_log.h>
#include <esp_timer.h>
#include <nvs.h>
#include <nvs_flash.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace {

constexpr const char* kTag = "app";

uint8_t LoadScene() {
    nvs_handle_t handle = 0;
    uint8_t scene = 0;
    if (nvs_open("fish", NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u8(handle, "scene", &scene);
        nvs_close(handle);
    }
    return scene > 16 ? 0 : scene;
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
    tank_init();

    uint8_t scene = LoadScene();
    bool entered = true;
    // 帧缓冲先分配，再开 Wi-Fi，避免堆被协议栈切碎。
    wifi_start();

    int64_t last = esp_timer_get_time();
    while (true) {
        const int64_t frame_start = esp_timer_get_time();
        float dt = static_cast<float>(frame_start - last) / 1000000.0f;
        last = frame_start;
        if (dt < 0) {
            dt = 0;
        }

        aht20_poll();
        const ButtonEvent ev = button_poll();
        if (ev == ButtonEvent::Short) {
            if (scene == 15 && photo_waiting()) {
                photo_cancel();
            }
            if (scene == 16 && provision_handle_short()) {
                entered = true;
            } else {
                scene = static_cast<uint8_t>((scene + 1) % 17);
                SaveScene(scene);
                entered = true;
                const char* name = "tank";
                if (scene == 1) {
                    name = "info";
                } else if (scene == 2) {
                    name = "tree";
                } else if (scene == 3) {
                    name = "bars";
                } else if (scene == 4) {
                    name = "flame";
                } else if (scene == 5) {
                    name = "solar";
                } else if (scene == 6) {
                    name = "firework";
                } else if (scene == 7) {
                    name = "firefly";
                } else if (scene == 8) {
                    name = "moon";
                } else if (scene == 9) {
                    name = "rose";
                } else if (scene == 10) {
                    name = "petal";
                } else if (scene == 11) {
                    name = "clock";
                } else if (scene == 12) {
                    name = "heart";
                } else if (scene == 13) {
                    name = "year";
                } else if (scene == 14) {
                    name = "birth";
                } else if (scene == 15) {
                    name = "photo";
                } else if (scene == 16) {
                    name = "provision";
                }
                ESP_LOGI(kTag, "scene %s", name);
            }
        } else if (ev == ButtonEvent::Long && scene == 0) {
            tank_feed();
        } else if (ev == ButtonEvent::Long && scene == 15) {
            photo_begin_wait();
        } else if (ev == ButtonEvent::Long && scene == 16) {
            provision_handle_long();
            entered = true;
        }

        if (scene == 0) {
            tank_frame(dt, entered);
        } else if (scene == 1) {
            info_frame(entered);
        } else if (scene == 2) {
            tree_frame(dt);
        } else if (scene == 3) {
            bars_frame(dt);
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
            rose_frame(dt);
        } else if (scene == 10) {
            petal_frame(dt);
        } else if (scene == 11) {
            clock_frame(dt);
        } else if (scene == 12) {
            heart_frame(dt);
        } else if (scene == 13) {
            count_year_frame(dt, entered);
        } else if (scene == 14) {
            count_birth_frame(dt, entered);
        } else if (scene == 15) {
            photo_frame(dt);
        } else if (scene == 16) {
            provision_frame(entered);
        }
        entered = false;

        const int spent_ms = static_cast<int>((esp_timer_get_time() - frame_start) / 1000);
        int remain = 50 - spent_ms;
        if (remain < 1) {
            remain = 1;
        }
        vTaskDelay(pdMS_TO_TICKS(remain));
    }
}
