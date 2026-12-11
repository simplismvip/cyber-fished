#include "wifi_time.hpp"

#include "wifi_config.h"

#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_sntp.h>
#include <esp_wifi.h>

#include <atomic>
#include <cstring>
#include <ctime>

namespace {

constexpr const char* kTag = "wifi";
std::atomic<bool> s_up{false};
bool s_sntp = false;

void StartSntp() {
    if (s_sntp) {
        return;
    }
    s_sntp = true;
    setenv("TZ", "CST-8", 1);
    tzset();
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "ntp.aliyun.com");
    esp_sntp_setservername(1, "pool.ntp.org");
    esp_sntp_init();
    ESP_LOGI(kTag, "sntp started");
}

void OnEvent(void*, esp_event_base_t base, int32_t id, void*) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_up = false;
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        s_up = true;
        ESP_LOGI(kTag, "got ip");
        StartSntp();
    }
}

}  // namespace

void wifi_start() {
    if (FISH_WIFI_SSID[0] == '\0') {
        ESP_LOGI(kTag, "未配置 Wi-Fi，时间场景显示 --:-- 。编辑 main/wifi_config.h 后重新编译");
        return;
    }

    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    esp_err_t err = esp_wifi_init(&init);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "wifi init: %s", esp_err_to_name(err));
        return;
    }
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &OnEvent, nullptr);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &OnEvent, nullptr);

    wifi_config_t cfg = {};
    std::strncpy(reinterpret_cast<char*>(cfg.sta.ssid), FISH_WIFI_SSID, sizeof(cfg.sta.ssid) - 1);
    std::strncpy(reinterpret_cast<char*>(cfg.sta.password), FISH_WIFI_PASS, sizeof(cfg.sta.password) - 1);
    cfg.sta.threshold.authmode = FISH_WIFI_PASS[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    cfg.sta.pmf_cfg.capable = true;
    cfg.sta.pmf_cfg.required = false;

    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &cfg);
    esp_wifi_start();
    esp_wifi_set_ps(WIFI_PS_NONE);
    esp_log_level_set("wifi", ESP_LOG_WARN);
    ESP_LOGI(kTag, "connecting to %s, free internal %u", FISH_WIFI_SSID,
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
}

bool wifi_connected() { return s_up.load(); }

bool time_valid() {
    const time_t now = time(nullptr);
    return now > 1700000000;
}
