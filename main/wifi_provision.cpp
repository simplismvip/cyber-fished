#include "wifi_provision.hpp"

#include "wifi_time.hpp"

#include <esp_event.h>
#include <esp_http_server.h>
#include <esp_log.h>
#include <esp_mac.h>
#include <esp_netif.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <esp_wifi.h>

#include <cstring>

namespace {

constexpr const char* kTag = "wifi_prov";

ProvState s_state = ProvState::Idle;
char s_ap_ssid[32] = {};
httpd_handle_t s_server = nullptr;
esp_timer_handle_t s_reboot_timer = nullptr;

bool EnsureNetifAndEvents() {
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(kTag, "netif_init: %s", esp_err_to_name(err));
        return false;
    }
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(kTag, "event_loop: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

bool EnsureWifiInit() {
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    esp_err_t err = esp_wifi_init(&init);
    if (err == ESP_OK) {
        return true;
    }
    if (err == ESP_ERR_INVALID_STATE) {
        return true;
    }
    ESP_LOGE(kTag, "wifi_init: %s", esp_err_to_name(err));
    return false;
}

void BuildApSsid() {
    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(s_ap_ssid, sizeof(s_ap_ssid), "Fished-%02X%02X", mac[4], mac[5]);
}

int HexVal(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

void UrlDecode(const char* in, char* out, size_t out_len) {
    if (out_len == 0) {
        return;
    }
    size_t o = 0;
    for (size_t i = 0; in[i] != '\0' && o + 1 < out_len; ++i) {
        if (in[i] == '+') {
            out[o++] = ' ';
        } else if (in[i] == '%' && in[i + 1] && in[i + 2]) {
            const int hi = HexVal(in[i + 1]);
            const int lo = HexVal(in[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out[o++] = static_cast<char>((hi << 4) | lo);
                i += 2;
            } else {
                out[o++] = in[i];
            }
        } else {
            out[o++] = in[i];
        }
    }
    out[o] = '\0';
}

bool ParseFormField(const char* body, const char* key, char* out, size_t out_len) {
    const size_t key_len = strlen(key);
    const char* p = body;
    while (p && *p) {
        const char* amp = strchr(p, '&');
        const size_t seg_len = amp ? static_cast<size_t>(amp - p) : strlen(p);
        if (seg_len > key_len + 1 && p[key_len] == '=' && strncmp(p, key, key_len) == 0) {
            char tmp[128] = {};
            const size_t copy = seg_len - key_len - 1;
            if (copy >= sizeof(tmp)) {
                return false;
            }
            memcpy(tmp, p + key_len + 1, copy);
            tmp[copy] = '\0';
            UrlDecode(tmp, out, out_len);
            return true;
        }
        if (!amp) {
            break;
        }
        p = amp + 1;
    }
    return false;
}

void RebootTimerCb(void*) {
    esp_restart();
}

void ScheduleReboot() {
    if (s_reboot_timer) {
        esp_timer_stop(s_reboot_timer);
        esp_timer_delete(s_reboot_timer);
        s_reboot_timer = nullptr;
    }
    const esp_timer_create_args_t args = {
        .callback = &RebootTimerCb,
        .arg = nullptr,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "wifi_prov_reboot",
        .skip_unhandled_events = false,
    };
    if (esp_timer_create(&args, &s_reboot_timer) != ESP_OK) {
        esp_restart();
        return;
    }
    esp_timer_start_once(s_reboot_timer, 800 * 1000);
}

esp_err_t RootGet(httpd_req_t* req) {
    static constexpr char kHtml[] =
        "<!DOCTYPE html><html><head><meta charset=utf-8><title>配网</title></head>"
        "<body><h3>Wi-Fi 配网</h3>"
        "<form method=POST action=/save>"
        "SSID:<br><input name=ssid><br>"
        "密码:<br><input name=pass type=password><br>"
        "<button type=submit>保存</button>"
        "</form></body></html>";
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, kHtml, HTTPD_RESP_USE_STRLEN);
}

esp_err_t SavePost(httpd_req_t* req) {
    s_state = ProvState::Saving;

    char body[256] = {};
    int total = 0;
    while (total < static_cast<int>(sizeof(body) - 1)) {
        const int r = httpd_req_recv(req, body + total, sizeof(body) - 1 - total);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (r <= 0) {
            break;
        }
        total += r;
        if (total < static_cast<int>(sizeof(body) - 1) &&
            static_cast<size_t>(total) >= req->content_len) {
            break;
        }
    }
    body[total] = '\0';

    char ssid[sizeof(wifi_config_t::sta.ssid)] = {};
    char pass[sizeof(wifi_config_t::sta.password)] = {};
    const bool have_ssid = ParseFormField(body, "ssid", ssid, sizeof(ssid));
    ParseFormField(body, "pass", pass, sizeof(pass));

    if (!have_ssid || ssid[0] == '\0' || !wifi_save_credentials(ssid, pass)) {
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_sendstr(req, "保存失败");
        s_state = ProvState::Portal;
        return ESP_OK;
    }

    s_state = ProvState::Rebooting;
    static constexpr char kOk[] =
        "<!DOCTYPE html><html><head><meta charset=utf-8></head>"
        "<body><p>OK，设备重启中…</p></body></html>";
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_send(req, kOk, HTTPD_RESP_USE_STRLEN);

    ScheduleReboot();
    return ESP_OK;
}

bool StartHttpServer() {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    config.lru_purge_enable = true;

    if (httpd_start(&s_server, &config) != ESP_OK) {
        ESP_LOGE(kTag, "httpd_start failed");
        return false;
    }

    httpd_uri_t root = {.uri = "/", .method = HTTP_GET, .handler = RootGet, .user_ctx = nullptr};
    httpd_uri_t save = {
        .uri = "/save", .method = HTTP_POST, .handler = SavePost, .user_ctx = nullptr};
    httpd_register_uri_handler(s_server, &root);
    httpd_register_uri_handler(s_server, &save);
    return true;
}

}  // namespace

bool wifi_provision_start() {
    wifi_clear_credentials();

    if (!EnsureNetifAndEvents()) {
        return false;
    }
    esp_netif_create_default_wifi_ap();

    if (!EnsureWifiInit()) {
        return false;
    }

    BuildApSsid();

    wifi_config_t ap_cfg = {};
    snprintf(reinterpret_cast<char*>(ap_cfg.ap.ssid), sizeof(ap_cfg.ap.ssid), "%s", s_ap_ssid);
    ap_cfg.ap.ssid_len = static_cast<uint8_t>(strlen(s_ap_ssid));
    ap_cfg.ap.password[0] = '\0';
    ap_cfg.ap.channel = 6;
    ap_cfg.ap.max_connection = 4;
    ap_cfg.ap.authmode = WIFI_AUTH_OPEN;
    ap_cfg.ap.pmf_cfg.required = false;

    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_AP);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "set_mode: %s", esp_err_to_name(err));
        return false;
    }
    err = esp_wifi_set_config(WIFI_IF_AP, &ap_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "set_config: %s", esp_err_to_name(err));
        return false;
    }
    err = esp_wifi_start();
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "wifi_start: %s", esp_err_to_name(err));
        return false;
    }

    if (!StartHttpServer()) {
        esp_wifi_stop();
        return false;
    }

    s_state = ProvState::Portal;
    ESP_LOGI(kTag, "portal up ssid=%s (open)", s_ap_ssid);
    return true;
}

void wifi_provision_stop() {
    if (s_reboot_timer) {
        esp_timer_stop(s_reboot_timer);
        esp_timer_delete(s_reboot_timer);
        s_reboot_timer = nullptr;
    }
    if (s_server) {
        httpd_stop(s_server);
        s_server = nullptr;
    }
    esp_wifi_stop();
    s_state = ProvState::Idle;
}

ProvState wifi_provision_state() { return s_state; }

const char* wifi_provision_ap_ssid() { return s_ap_ssid; }