#include "wifi_time.hpp"

#include "wifi_config.h"

#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_sntp.h>
#include <esp_wifi.h>
#include <nvs.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace {

constexpr const char* kTag = "wifi";
constexpr const char* kNvsNs = "wifi";
constexpr const char* kNvsSsid = "ssid";
constexpr const char* kNvsPass = "pass";

std::atomic<bool> s_up{false};
std::atomic<uint32_t> s_ip_addr{0};
bool s_sntp = false;
bool s_wifi_inited = false;
// wifi_start() 可重入（取消配网后要回到 STA），netif 和事件处理器只建一次。
bool s_sta_netif = false;
bool s_handlers = false;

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

void OnEvent(void*, esp_event_base_t base, int32_t id, void* data) {
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_up = false;
        s_ip_addr.store(0);
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP && data != nullptr) {
        const auto* ev = static_cast<ip_event_got_ip_t*>(data);
        s_ip_addr.store(ev->ip_info.ip.addr);
        s_up = true;
        ESP_LOGI(kTag, "got ip");
        StartSntp();
    }
}

bool NvsReadCredentials(char* ssid, size_t ssid_len, char* pass, size_t pass_len) {
    if (ssid_len > 0) {
        ssid[0] = '\0';
    }
    if (pass_len > 0) {
        pass[0] = '\0';
    }
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }
    size_t len = ssid_len;
    if (nvs_get_str(handle, kNvsSsid, ssid, &len) != ESP_OK && ssid_len > 0) {
        ssid[0] = '\0';
    }
    len = pass_len;
    if (nvs_get_str(handle, kNvsPass, pass, &len) != ESP_OK && pass_len > 0) {
        pass[0] = '\0';
    }
    nvs_close(handle);
    return ssid_len > 0 && ssid[0] != '\0';
}

}  // namespace

void wifi_start() {
    char ssid[sizeof(wifi_config_t::sta.ssid)] = {};
    char pass[sizeof(wifi_config_t::sta.password)] = {};

    if (FISH_WIFI_SSID[0] != '\0') {
        std::strncpy(ssid, FISH_WIFI_SSID, sizeof(ssid) - 1);
        std::strncpy(pass, FISH_WIFI_PASS, sizeof(pass) - 1);
    } else if (!NvsReadCredentials(ssid, sizeof(ssid), pass, sizeof(pass))) {
        ESP_LOGI(kTag, "未配置 Wi-Fi，时间场景显示 --:-- 。配网或编辑 main/wifi_config.h 后重新编译");
        return;
    }

    if (ssid[0] == '\0') {
        ESP_LOGI(kTag, "未配置 Wi-Fi，时间场景显示 --:-- 。配网或编辑 main/wifi_config.h 后重新编译");
        return;
    }

    esp_netif_init();
    esp_event_loop_create_default();
    if (!s_sta_netif) {
        if (esp_netif_get_handle_from_ifkey("WIFI_STA_DEF") == nullptr) {
            esp_netif_create_default_wifi_sta();
        }
        s_sta_netif = true;
    }

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    esp_err_t err = esp_wifi_init(&init);
    // 配网路径已经 esp_wifi_init 过，这里会拿到 INVALID_STATE，属于正常重入。
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(kTag, "wifi init: %s", esp_err_to_name(err));
        return;
    }
    s_wifi_inited = true;
    if (!s_handlers) {
        esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &OnEvent, nullptr);
        esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &OnEvent, nullptr);
        s_handlers = true;
    }

    wifi_config_t cfg = {};
    snprintf(reinterpret_cast<char*>(cfg.sta.ssid), sizeof(cfg.sta.ssid), "%s", ssid);
    snprintf(reinterpret_cast<char*>(cfg.sta.password), sizeof(cfg.sta.password), "%s", pass);
    cfg.sta.threshold.authmode = pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    cfg.sta.pmf_cfg.capable = true;
    cfg.sta.pmf_cfg.required = false;

    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &cfg);
    esp_wifi_start();
    esp_wifi_set_ps(WIFI_PS_NONE);
    esp_log_level_set("wifi", ESP_LOG_WARN);
    ESP_LOGI(kTag, "connecting to %s, free internal %u", ssid,
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
}

bool wifi_connected() { return s_up.load(); }

bool wifi_ip(char* buf, size_t len) {
    if (buf == nullptr || len == 0) {
        return false;
    }
    buf[0] = '\0';
    const uint32_t addr = s_ip_addr.load();
    if (addr == 0) {
        return false;
    }
    esp_ip4_addr_t ip = {};
    ip.addr = addr;
    return esp_ip4addr_ntoa(&ip, buf, static_cast<int>(len)) != nullptr && buf[0] != '\0';
}

bool time_valid() {
    const time_t now = time(nullptr);
    return now > 1700000000;
}

bool wifi_has_credentials() {
    if (FISH_WIFI_SSID[0] != '\0') {
        return true;
    }
    char ssid[sizeof(wifi_config_t::sta.ssid)] = {};
    char pass[sizeof(wifi_config_t::sta.password)] = {};
    return NvsReadCredentials(ssid, sizeof(ssid), pass, sizeof(pass));
}

void wifi_sta_suspend() {
    if (!s_wifi_inited) {
        return;
    }
    esp_wifi_disconnect();
    esp_wifi_stop();
    s_up = false;
}

bool wifi_save_credentials(const char* ssid, const char* pass) {
    if (ssid == nullptr || ssid[0] == '\0') {
        return false;
    }
    if (pass == nullptr) {
        pass = "";
    }
    if (std::strlen(ssid) > sizeof(wifi_config_t::sta.ssid) - 1) {
        return false;
    }
    if (std::strlen(pass) > sizeof(wifi_config_t::sta.password) - 1) {
        return false;
    }
    nvs_handle_t handle = 0;
    if (nvs_open(kNvsNs, NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    esp_err_t err = nvs_set_str(handle, kNvsSsid, ssid);
    if (err == ESP_OK) {
        err = nvs_set_str(handle, kNvsPass, pass);
    }
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err == ESP_OK;
}