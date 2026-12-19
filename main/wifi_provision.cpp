#include "wifi_provision.hpp"

#include "pet_http.hpp"

#include "wifi_time.hpp"

#include <esp_event.h>
#include <esp_http_server.h>
#include <esp_log.h>
#include <esp_mac.h>
#include <esp_netif.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <esp_wifi.h>

#include <cctype>
#include <cstdio>
#include <cstring>

namespace {

constexpr const char* kTag = "wifi_prov";
constexpr int kScanMax = 24;
constexpr size_t kPageCap = 6144;

ProvState s_state = ProvState::Idle;
char s_ap_ssid[32] = {};
httpd_handle_t s_server = nullptr;
esp_timer_handle_t s_reboot_timer = nullptr;
bool s_ap_netif = false;
char s_page[kPageCap];

struct ApItem {
    char ssid[33];
    int8_t rssi;
};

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

void Append(char* dst, size_t cap, size_t* n, const char* s) {
    if (dst == nullptr || n == nullptr || s == nullptr || cap == 0) {
        return;
    }
    while (*s != '\0' && *n + 1 < cap) {
        dst[(*n)++] = *s++;
    }
    dst[*n] = '\0';
}

void AppendEscaped(char* dst, size_t cap, size_t* n, const char* s) {
    if (s == nullptr) {
        return;
    }
    for (; *s != '\0'; ++s) {
        const char* rep = nullptr;
        switch (*s) {
            case '&':
                rep = "&amp;";
                break;
            case '<':
                rep = "&lt;";
                break;
            case '>':
                rep = "&gt;";
                break;
            case '"':
                rep = "&quot;";
                break;
            case '\'':
                rep = "&#39;";
                break;
            default:
                break;
        }
        if (rep != nullptr) {
            Append(dst, cap, n, rep);
        } else if (*n + 1 < cap) {
            dst[(*n)++] = *s;
            dst[*n] = '\0';
        }
    }
}

bool NameLooks5G(const char* ssid) {
    if (ssid == nullptr || ssid[0] == '\0') {
        return false;
    }
    char low[33] = {};
    size_t n = 0;
    for (; ssid[n] != '\0' && n + 1 < sizeof(low); ++n) {
        low[n] = static_cast<char>(std::tolower(static_cast<unsigned char>(ssid[n])));
    }
    low[n] = '\0';
    if (std::strstr(low, "5ghz") != nullptr || std::strstr(low, "5.8g") != nullptr ||
        std::strstr(low, "5g-") != nullptr || std::strstr(low, "-5g") != nullptr ||
        std::strstr(low, "_5g") != nullptr || std::strstr(low, "5g_") != nullptr) {
        return true;
    }
    return n >= 2 && low[n - 2] == '5' && low[n - 1] == 'g';
}

bool Channel24G(uint8_t channel) {
    return channel >= 1 && channel <= 14;
}

int ScanAps(ApItem* out, int max) {
    if (out == nullptr || max <= 0) {
        return 0;
    }
    wifi_scan_config_t cfg = {};
    cfg.show_hidden = false;
    cfg.scan_type = WIFI_SCAN_TYPE_ACTIVE;
    if (esp_wifi_scan_start(&cfg, true) != ESP_OK) {
        ESP_LOGW(kTag, "scan failed");
        return 0;
    }
    uint16_t found = 0;
    if (esp_wifi_scan_get_ap_num(&found) != ESP_OK || found == 0) {
        return 0;
    }
    if (found > 40) {
        found = 40;
    }
    static wifi_ap_record_t recs[40];
    std::memset(recs, 0, sizeof(recs));
    uint16_t got = found;
    if (esp_wifi_scan_get_ap_records(&got, recs) != ESP_OK) {
        return 0;
    }
    int n = 0;
    for (uint16_t i = 0; i < got; ++i) {
        const char* ssid = reinterpret_cast<const char*>(recs[i].ssid);
        if (ssid[0] == '\0' || !Channel24G(recs[i].primary) || NameLooks5G(ssid)) {
            continue;
        }
        if (std::strcmp(ssid, s_ap_ssid) == 0) {
            continue;
        }
        int exist = -1;
        for (int j = 0; j < n; ++j) {
            if (std::strcmp(out[j].ssid, ssid) == 0) {
                exist = j;
                break;
            }
        }
        if (exist >= 0) {
            if (recs[i].rssi > out[exist].rssi) {
                out[exist].rssi = recs[i].rssi;
            }
            continue;
        }
        if (n >= max) {
            continue;
        }
        std::snprintf(out[n].ssid, sizeof(out[n].ssid), "%s", ssid);
        out[n].rssi = recs[i].rssi;
        ++n;
    }
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            if (out[j].rssi > out[i].rssi) {
                const ApItem tmp = out[i];
                out[i] = out[j];
                out[j] = tmp;
            }
        }
    }
    return n;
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
    ApItem aps[kScanMax] = {};
    const int n = ScanAps(aps, kScanMax);
    size_t len = 0;
    s_page[0] = '\0';
    Append(s_page, kPageCap, &len,
           "<!DOCTYPE html><html><head><meta charset=utf-8>"
           "<meta name=viewport content=\"width=device-width,initial-scale=1\">"
           "<title>配网</title>"
           "<style>body{font-family:sans-serif;max-width:28rem;margin:24px auto;padding:0 16px;"
           "line-height:1.55;color:#222}h3{margin:0 0 8px}p,li{color:#444}"
           "label{display:block;margin-top:14px}select,input,button{width:100%;box-sizing:border-box;"
           "margin-top:6px;padding:10px;font-size:16px}button{margin-top:16px}</style></head><body>"
           "<h3>Wi-Fi 配网</h3>"
           "<p>请选择 2.4G 网络，填密码后保存。板子不支持 5G。</p>"
           "<form method=POST action=/save>"
           "<label>Wi-Fi 账号<select name=ssid>");
    if (n <= 0) {
        Append(s_page, kPageCap, &len, "<option value=\"\">没有扫到可用网络</option>");
    } else {
        Append(s_page, kPageCap, &len, "<option value=\"\">请选择 Wi-Fi</option>");
        for (int i = 0; i < n; ++i) {
            Append(s_page, kPageCap, &len, "<option value=\"");
            AppendEscaped(s_page, kPageCap, &len, aps[i].ssid);
            Append(s_page, kPageCap, &len, "\">");
            AppendEscaped(s_page, kPageCap, &len, aps[i].ssid);
            Append(s_page, kPageCap, &len, "</option>");
        }
    }
    Append(s_page, kPageCap, &len,
           "</select></label>"
           "<label>密码<input name=pass type=password maxlength=64></label>"
           "<button type=submit>保存</button></form>"
           "<p><a href=/>重新扫描</a></p>"
           "<h3>怎么用</h3><ol>"
           "<li>保存后板子会连接Wi-Fi然后重启。</li>"
           "<li>短按 BOOT 切换画面，长按 BOOT重新配网。</li>"
           "<li><b>手机和板子连上同一网络</b>，在浏览器输入屏幕上的 IP地址进入配置页面。</li>"
           "</ol></body></html>");
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, s_page, HTTPD_RESP_USE_STRLEN);
}

esp_err_t SavePost(httpd_req_t* req) {
    s_state = ProvState::Saving;

    char body[384] = {};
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
    if (s_server != nullptr) {
        return true;
    }
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    config.lru_purge_enable = true;
    config.stack_size = 8192;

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

// 开热点失败时回到 STA。凭证没被改过，所以直接 wifi_start() 就能连回原网络；
// 没有凭证时它会自己打日志返回。少了这一步的话，失败后射频已经停了、
// NVS 里的凭证还在，设备就此掉网且屏幕上还显示「长按开始」。
void RollbackToSta() {
    if (s_server != nullptr) {
        httpd_stop(s_server);
        s_server = nullptr;
    }
    esp_wifi_stop();
    s_state = ProvState::Idle;
    wifi_start();
}

bool wifi_provision_start() {
    // 已在配网中就不要再拉起一遍，否则会多出第二个 AP netif 和 httpd 实例，
    // 失败路径还会把热点停掉，屏幕上却还显示「连 Fished-xx」。
    if (s_state != ProvState::Idle) {
        ESP_LOGW(kTag, "portal already up (state %d)", static_cast<int>(s_state));
        return true;
    }

    // 配网页面也用 80 端口。先停掉团子的页面，避免两个服务抢同一个端口。
    pet_http_stop();

    // 只停 STA，NVS 凭证原样保留：配网失败或用户取消时还能连回原网络。
    // 凭证只在 SavePost 收到新值并写入成功时才被覆盖。
    wifi_sta_suspend();

    if (!EnsureNetifAndEvents()) {
        RollbackToSta();
        return false;
    }
    if (!s_ap_netif) {
        // 必须判空：这个函数失败时返回 NULL，不是错误码。失败却照样置 true 的话，
        // SoftAP netif 就再也建不起来，直到重启前热点都拉不起来。
        esp_netif_t* ap_netif = esp_netif_create_default_wifi_ap();
        if (ap_netif == nullptr) {
            ESP_LOGE(kTag, "create ap netif failed");
            RollbackToSta();
            return false;
        }
        s_ap_netif = true;
    }
    if (esp_netif_get_handle_from_ifkey("WIFI_STA_DEF") == nullptr) {
        // 扫附近网络需要 STA。热点继续开着，手机还能停在配网页上。
        if (esp_netif_create_default_wifi_sta() == nullptr) {
            ESP_LOGE(kTag, "create sta netif failed");
            RollbackToSta();
            return false;
        }
    }

    if (!EnsureWifiInit()) {
        RollbackToSta();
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

    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_APSTA);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "set_mode: %s", esp_err_to_name(err));
        RollbackToSta();
        return false;
    }
    err = esp_wifi_set_config(WIFI_IF_AP, &ap_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "set_config: %s", esp_err_to_name(err));
        RollbackToSta();
        return false;
    }
    err = esp_wifi_start();
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "wifi_start: %s", esp_err_to_name(err));
        RollbackToSta();
        return false;
    }

    if (!StartHttpServer()) {
        RollbackToSta();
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
    // 取消配网不能把设备留在断网状态。凭证没被改过，直接回 STA。
    // 没有任何凭证时 wifi_start() 会自己打日志返回。
    wifi_start();
}

ProvState wifi_provision_state() { return s_state; }

const char* wifi_provision_ap_ssid() { return s_ap_ssid; }