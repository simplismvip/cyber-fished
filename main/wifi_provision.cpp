#include "wifi_provision.hpp"

#include "button.hpp"
#include "pet_http.hpp"
#include "provision_form.hpp"
#include "provision_radio.hpp"
#include "wifi_time.hpp"

#include <esp_event.h>
#include <esp_http_server.h>
#include <esp_log.h>
#include <esp_mac.h>
#include <esp_netif.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <nvs.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>
#include <cstdio>
#include <cstring>

namespace {

constexpr const char* kTag = "wifi_prov";
constexpr int kScanMax = 16;
constexpr size_t kPageCap = 8192;
constexpr size_t kBodyCap = 512;
constexpr uint8_t kApChannel = 6;
constexpr int kConnectTimeoutMs = 15000;
constexpr int kPortalIdleMs = 10 * 60 * 1000;
// 每次 recv 超时 5 秒（HTTPD 默认），3 次就是 15 秒上限。
constexpr int kRecvTimeoutMax = 3;

std::atomic<ProvState> s_state{ProvState::Idle};
char s_ap_ssid[32] = {};
httpd_handle_t s_server = nullptr;
esp_timer_handle_t s_reboot_timer = nullptr;
esp_timer_handle_t s_idle_timer = nullptr;
bool s_ap_netif = false;
char s_page[kPageCap];

struct ApItem {
    char ssid[kProvSsidCap];
    int8_t rssi;
    wifi_auth_mode_t authmode;
};

// 只在热点开着的时候被 httpd 任务读；扫描和重开热点时服务是停的，不会撞上。
ApItem s_aps[kScanMax] = {};
std::atomic<int> s_ap_count{0};

struct Pending {
    char ssid[kProvSsidCap];
    char pass[kProvPassCap];
};

// httpd 任务先写完 s_pending 再置 s_pending_ready，主循环读到标志才取数据。
Pending s_pending;
std::atomic<bool> s_pending_ready{false};
std::atomic<bool> s_last_failed{false};
// 空闲定时器只置标志，拆服务仍然由主循环做。
std::atomic<bool> s_idle_cancel{false};

constexpr char kConnectingPage[] =
    "<!DOCTYPE html><html><head><meta charset=utf-8>"
    "<meta name=viewport content=\"width=device-width,initial-scale=1\">"
    "<meta http-equiv=refresh content=25;url=/>"
    "<title>配网</title></head><body>"
    "<p>正在连接，请稍候…</p>"
    "<p>连不上时页面会自动回到表单，设备屏幕上会显示失败。</p>"
    "</body></html>";

constexpr char kOverflowPage[] =
    "<!DOCTYPE html><html><head><meta charset=utf-8>"
    "<meta name=viewport content=\"width=device-width,initial-scale=1\">"
    "<title>配网</title></head><body>"
    "<p>附近网络太多，列表放不下。</p>"
    "<p>请在下面手填 Wi-Fi 名称。</p>"
    "<form method=POST action=/save>"
    "<label>Wi-Fi 名称<input name=ssid_manual maxlength=32 autocomplete=off></label>"
    "<label>密码<input name=pass type=password maxlength=64 autocomplete=off></label>"
    "<button type=submit>保存</button></form></body></html>";

esp_err_t RootGet(httpd_req_t* req);
esp_err_t SavePost(httpd_req_t* req);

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
    const esp_err_t err = esp_wifi_init(&init);
    if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) {
        return true;
    }
    ESP_LOGE(kTag, "wifi_init: %s", esp_err_to_name(err));
    return false;
}

bool EnsureApNetif() {
    if (s_ap_netif) {
        return true;
    }
    // 必须判空：这个函数失败时返回 NULL，不是错误码。失败却照样置 true 的话，
    // SoftAP netif 就再也建不起来，直到重启前热点都拉不起来。
    if (esp_netif_create_default_wifi_ap() == nullptr) {
        ESP_LOGE(kTag, "create ap netif failed");
        return false;
    }
    s_ap_netif = true;
    return true;
}

bool EnsureStaNetif() {
    // 扫附近网络需要 STA。没有凭证时 wifi_start() 会提前返回，STA netif 可能还没建。
    if (esp_netif_get_handle_from_ifkey("WIFI_STA_DEF") != nullptr) {
        return true;
    }
    if (esp_netif_create_default_wifi_sta() == nullptr) {
        ESP_LOGE(kTag, "create sta netif failed");
        return false;
    }
    return true;
}

void BuildApSsid() {
    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    std::snprintf(s_ap_ssid, sizeof(s_ap_ssid), "Fished-%02X%02X", mac[4], mac[5]);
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

void SaveBootSceneTank() {
    nvs_handle_t handle = 0;
    if (nvs_open("fish", NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    nvs_set_u8(handle, "scene", 0);
    nvs_commit(handle);
    nvs_close(handle);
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
        ESP_LOGE(kTag, "reboot timer create failed, restarting now");
        esp_restart();
        return;
    }
    // 不检查返回值的话，定时器起不来时设备会永远停在「重启中…」：
    // 短按被吞掉、长按被状态挡住，只能断电。
    if (esp_timer_start_once(s_reboot_timer, 800 * 1000) != ESP_OK) {
        ESP_LOGE(kTag, "reboot timer start failed, restarting now");
        esp_restart();
    }
}

void IdleTimerCb(void*) {
    s_idle_cancel = true;
}

void ArmIdleTimer() {
    if (s_idle_timer == nullptr) {
        const esp_timer_create_args_t args = {
            .callback = &IdleTimerCb,
            .arg = nullptr,
            .dispatch_method = ESP_TIMER_TASK,
            .name = "wifi_prov_idle",
            .skip_unhandled_events = true,
        };
        if (esp_timer_create(&args, &s_idle_timer) != ESP_OK) {
            // 没有超时保护也能用，只是热点不会自动关。
            s_idle_timer = nullptr;
            return;
        }
    }
    esp_timer_stop(s_idle_timer);
    esp_timer_start_once(s_idle_timer, static_cast<uint64_t>(kPortalIdleMs) * 1000);
}

void DisarmIdleTimer() {
    if (s_idle_timer != nullptr) {
        esp_timer_stop(s_idle_timer);
    }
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
    cfg.scan_time.active.min = 120;
    cfg.scan_time.active.max = 300;
    // 站点若还在连旧网络，扫描会直接失败，页面就会显示没有网络。
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(80));
    esp_err_t err = esp_wifi_scan_start(&cfg, true);
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "scan failed: %s", esp_err_to_name(err));
        esp_wifi_disconnect();
        vTaskDelay(pdMS_TO_TICKS(120));
        err = esp_wifi_scan_start(&cfg, true);
    }
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "scan retry failed: %s", esp_err_to_name(err));
        return 0;
    }
    uint16_t found = 0;
    if (esp_wifi_scan_get_ap_num(&found) != ESP_OK || found == 0) {
        ESP_LOGW(kTag, "scan found 0");
        esp_wifi_clear_ap_list();
        return 0;
    }
    ESP_LOGI(kTag, "scan found %u", static_cast<unsigned>(found));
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
        // 不再按名字里的 "5g" 过滤：ESP32-C3/S3 只有 2.4G 射频，扫到的信道一定是 1~14，
        // 名字过滤只会误杀双频合一路由器（SSID 叫 XXX-5G 时 2.4G 的那个 BSSID 会被删掉）。
        if (ssid[0] == '\0' || !Channel24G(recs[i].primary)) {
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
                out[exist].authmode = recs[i].authmode;
            }
            continue;
        }
        if (n >= max) {
            continue;
        }
        std::snprintf(out[n].ssid, sizeof(out[n].ssid), "%s", ssid);
        out[n].rssi = recs[i].rssi;
        out[n].authmode = recs[i].authmode;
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

void CacheScan() {
    s_ap_count = ScanAps(s_aps, kScanMax);
}

bool FindAp(const char* ssid, wifi_auth_mode_t* authmode) {
    const int n = s_ap_count.load();
    for (int i = 0; i < n; ++i) {
        if (std::strcmp(s_aps[i].ssid, ssid) == 0) {
            *authmode = s_aps[i].authmode;
            return true;
        }
    }
    return false;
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

bool BringUpAp() {
    wifi_config_t ap_cfg = {};
    std::snprintf(reinterpret_cast<char*>(ap_cfg.ap.ssid), sizeof(ap_cfg.ap.ssid), "%s", s_ap_ssid);
    ap_cfg.ap.ssid_len = static_cast<uint8_t>(std::strlen(s_ap_ssid));
    ap_cfg.ap.password[0] = '\0';
    ap_cfg.ap.channel = kApChannel;
    ap_cfg.ap.max_connection = 4;
    ap_cfg.ap.authmode = WIFI_AUTH_OPEN;
    ap_cfg.ap.pmf_cfg.required = false;

    // 扫描结束后只开热点，不再进 APSTA，避免射频再被扫描拖走。
    const wifi_mode_t portal_mode = provision_use_apsta() ? WIFI_MODE_APSTA : WIFI_MODE_AP;
    esp_err_t err = esp_wifi_set_mode(portal_mode);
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
    return true;
}

void StopPortal() {
    DisarmIdleTimer();
    if (s_server != nullptr) {
        httpd_stop(s_server);
        s_server = nullptr;
    }
    esp_wifi_stop();
}

// 开热点失败或用户取消时回到 STA。凭证没被改过，直接 wifi_start() 就能连回原网络；
// 没有凭证时它会自己打日志返回。少了这一步的话，失败后射频已经停了、
// NVS 里的凭证还在，设备就此掉网且屏幕上还显示「长按开始」。
void BackToSta() {
    StopPortal();
    s_state = ProvState::Idle;
    s_ap_count = 0;
    s_pending_ready = false;
    s_idle_cancel = false;
    wifi_sta_hold(false);
    wifi_start();
}

void StartPortal() {
    // 配网页面也用 80 端口。先停掉团子的页面，避免两个服务抢同一个端口。
    pet_http_stop();

    // 只停 STA，NVS 凭证原样保留：配网失败或用户取消时还能连回原网络。
    // 凭证只在试连成功后才被覆盖。
    wifi_sta_hold(true);
    wifi_sta_suspend();

    if (!EnsureNetifAndEvents() || !EnsureApNetif() || !EnsureStaNetif() || !EnsureWifiInit()) {
        BackToSta();
        return;
    }

    BuildApSsid();

    // 先用 STA 扫描。热点还没开，跳信道不会把 Fished-xxxx 藏起来。
    if (provision_scan_before_ap()) {
        esp_err_t err = esp_wifi_set_mode(WIFI_MODE_STA);
        if (err != ESP_OK) {
            ESP_LOGE(kTag, "set_mode sta: %s", esp_err_to_name(err));
            BackToSta();
            return;
        }
        err = esp_wifi_start();
        if (err != ESP_OK) {
            ESP_LOGE(kTag, "sta start: %s", esp_err_to_name(err));
            BackToSta();
            return;
        }
        CacheScan();
        esp_wifi_stop();
    }

    if (!BringUpAp() || !StartHttpServer()) {
        BackToSta();
        return;
    }

    // 扫描阻塞了主循环几秒，这期间按下的短按不能留到热点起来后被当成「取消」。
    button_flush();
    s_last_failed = false;
    s_state = ProvState::Portal;
    ArmIdleTimer();
    ESP_LOGI(kTag, "portal up ssid=%s (open) aps=%d", s_ap_ssid, s_ap_count.load());
}

// 试连失败后重开热点：扫描结果还是打开热点前那一份，不重扫。
void ReopenPortal() {
    wifi_sta_hold(true);
    wifi_sta_suspend();
    if (!BringUpAp() || !StartHttpServer()) {
        BackToSta();
        return;
    }
    // 试连阻塞了主循环最多 15 秒，同样要丢掉这期间积压的按键。
    button_flush();
    s_state = ProvState::Portal;
    ArmIdleTimer();
}

void TryConnectAndFinish() {
    // 响应已经在 SavePost 里发完，这里是主循环，不在 httpd 任务里，可以安全拆服务。
    StopPortal();
    s_pending_ready = false;

    const bool ok = wifi_try_connect(s_pending.ssid, s_pending.pass, kConnectTimeoutMs);
    if (ok && wifi_save_credentials(s_pending.ssid, s_pending.pass)) {
        SaveBootSceneTank();
        s_state = ProvState::Rebooting;
        ScheduleReboot();
        ESP_LOGI(kTag, "credentials verified and saved, rebooting");
        return;
    }
    if (ok) {
        ESP_LOGE(kTag, "connected but saving credentials failed");
    } else {
        ESP_LOGW(kTag, "trial connect failed, credentials untouched");
    }
    // NVS 里还是旧凭证，设备还能连回原网络。重开热点让用户重填。
    s_last_failed = true;
    ReopenPortal();
}

void OnIdleTimeout() {
    wifi_sta_list_t list = {};
    if (esp_wifi_ap_get_sta_list(&list) == ESP_OK && list.num > 0) {
        // 还有手机连着，再等一轮。
        ArmIdleTimer();
        return;
    }
    ESP_LOGW(kTag, "portal idle %d ms, back to STA", kPortalIdleMs);
    BackToSta();
}

esp_err_t SendPage(httpd_req_t* req, const char* status, const char* html) {
    if (status != nullptr) {
        httpd_resp_set_status(req, status);
    }
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, html, HTTPD_RESP_USE_STRLEN);
}

esp_err_t SendError(httpd_req_t* req, const char* status, const char* msg) {
    char page[512];
    std::snprintf(page, sizeof(page),
                  "<!DOCTYPE html><html><head><meta charset=utf-8>"
                  "<meta name=viewport content=\"width=device-width,initial-scale=1\">"
                  "<title>配网</title></head><body><p>%s</p>"
                  "<p><a href=/>返回重填</a></p></body></html>",
                  msg);
    return SendPage(req, status, page);
}

esp_err_t RootGet(httpd_req_t* req) {
    size_t len = 0;
    s_page[0] = '\0';
    Append(s_page, kPageCap, &len,
           "<!DOCTYPE html><html><head><meta charset=utf-8>"
           "<meta name=viewport content=\"width=device-width,initial-scale=1\">"
           "<title>配网</title>"
           "<style>body{font-family:sans-serif;max-width:28rem;margin:24px auto;padding:0 16px;"
           "line-height:1.55;color:#222}h3{margin:0 0 8px}p,li{color:#444}"
           "label{display:block;margin-top:14px}select,input,button{width:100%;box-sizing:border-box;"
           "margin-top:6px;padding:10px;font-size:16px}button{margin-top:16px}"
           ".hint{font-size:13px;color:#666;margin:6px 0 0}</style></head><body>"
           "<h3>Wi-Fi 配网</h3>"
           "<p>请选择 2.4G 网络，填密码后保存。板子不支持 5G。</p>"
           "<form method=POST action=/save>"
           "<label>从列表选择<select name=ssid>");
    if (s_ap_count.load() <= 0) {
        Append(s_page, kPageCap, &len, "<option value=\"\">没有扫到可用网络</option>");
    } else {
        Append(s_page, kPageCap, &len, "<option value=\"\">请选择 Wi-Fi</option>");
        for (int i = 0; i < s_ap_count.load(); ++i) {
            Append(s_page, kPageCap, &len, "<option value=\"");
            AppendEscaped(s_page, kPageCap, &len, s_aps[i].ssid);
            Append(s_page, kPageCap, &len, "\">");
            AppendEscaped(s_page, kPageCap, &len, s_aps[i].ssid);
            Append(s_page, kPageCap, &len, "</option>");
        }
    }
    Append(s_page, kPageCap, &len,
           "</select></label>"
           "<label>列表里没有？在这里手填（隐藏网络也可以）"
           "<input name=ssid_manual maxlength=32 autocomplete=off></label>"
           "<p class=hint>手填优先于列表。名称最多 32 字节，一个汉字算 3 字节。</p>"
           "<label>密码<input name=pass type=password maxlength=64 autocomplete=off></label>"
           "<p class=hint>8~64 位；开放网络请留空。</p>"
           "<button type=submit>保存</button></form>"
           "<p>列表是打开热点前扫到的。没有你的网络时，短按取消后再长按重扫。</p>"
           "<h3>怎么用</h3><ol>"
           "<li>保存后板子会先试连，连上了才重启。</li>"
           "<li>短按 BOOT 切换画面，任意画面长按 BOOT 重新配网。</li>"
           "<li><b>手机和板子连上同一网络</b>，在浏览器输入屏幕上的 IP地址进入配置页面。</li>"
           "</ol></body></html>");
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    if (len + 1 >= kPageCap) {
        // Append 会在缓冲满时静默截断，截断出来的 HTML 表单是坏的。
        ESP_LOGW(kTag, "portal page overflow (%u bytes), serving fallback",
                 static_cast<unsigned>(len));
        return httpd_resp_send(req, kOverflowPage, HTTPD_RESP_USE_STRLEN);
    }
    return httpd_resp_send(req, s_page, HTTPD_RESP_USE_STRLEN);
}

esp_err_t SavePost(httpd_req_t* req) {
    // 只在热点空闲时收表单：重复提交直接挡掉，避免覆盖正在试连的凭证。
    if (s_state.load() != ProvState::Portal || s_pending_ready.load()) {
        return SendError(req, "409 Conflict", "上一次提交还在处理，请稍候");
    }
    if (req->content_len >= kBodyCap) {
        return SendError(req, "400 Bad Request", "表单太长");
    }

    char body[kBodyCap] = {};
    int total = 0;
    int timeouts = 0;
    while (total < static_cast<int>(sizeof(body) - 1)) {
        const int r = httpd_req_recv(req, body + total, sizeof(body) - 1 - total);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            // 没有上限的话，客户端连上但不发数据就会把这个工作任务永久占住，
            // 配网页面对其他请求全部无响应。
            if (++timeouts > kRecvTimeoutMax) {
                ESP_LOGW(kTag, "save: body read timed out");
                break;
            }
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

    char picked[kProvSsidCap] = {};
    char typed[kProvSsidCap] = {};
    char pass[kProvPassCap] = {};
    const FieldResult picked_r = ProvParseField(body, "ssid", picked, sizeof(picked));
    const FieldResult typed_r = ProvParseField(body, "ssid_manual", typed, sizeof(typed));
    const FieldResult pass_r = ProvParseField(body, "pass", pass, sizeof(pass));

    const char* err = nullptr;
    const char* ssid = nullptr;
    if (typed_r == FieldResult::TooLong) {
        err = "Wi-Fi 名称太长（最多 32 字节）";
    } else if (typed[0] != '\0') {
        ssid = typed;  // 手填优先：隐藏网络只能这么填
    } else if (picked_r == FieldResult::TooLong) {
        err = "Wi-Fi 名称太长（最多 32 字节）";
    } else if (picked[0] == '\0') {
        err = "请选择或填写 Wi-Fi 名称";
    } else {
        ssid = picked;
    }

    if (err == nullptr && pass_r == FieldResult::TooLong) {
        err = "密码太长（最多 64 字节）";
    }
    if (err == nullptr && pass[0] != '\0') {
        const size_t pass_len = std::strlen(pass);
        if (pass_len < 8 || pass_len > kProvPassMax) {
            err = "密码需 8~64 位；开放网络请留空";
        }
    }
    if (err == nullptr && pass[0] == '\0') {
        wifi_auth_mode_t authmode = WIFI_AUTH_OPEN;
        if (FindAp(ssid, &authmode) && authmode != WIFI_AUTH_OPEN) {
            err = "这个网络需要密码";
        }
    }
    if (err != nullptr) {
        return SendError(req, "400 Bad Request", err);
    }

    // 只置待处理标志：停服务、切射频、试连都由主循环做。
    // 试连成功才写 NVS，失败时旧凭证原样保留，设备还能连回原网络。
    std::snprintf(s_pending.ssid, sizeof(s_pending.ssid), "%s", ssid);
    std::snprintf(s_pending.pass, sizeof(s_pending.pass), "%s", pass);
    s_pending_ready = true;
    ESP_LOGI(kTag, "got form for %s, trying", ssid);
    return SendPage(req, nullptr, kConnectingPage);
}

}  // namespace

bool wifi_provision_start() {
    // 已在配网中就不要再拉起一遍，否则会多出第二个 AP netif 和 httpd 实例，
    // 失败路径还会把热点停掉，屏幕上却还显示「连 Fished-xx」。
    if (s_state.load() != ProvState::Idle) {
        ESP_LOGW(kTag, "portal already up (state %d)", static_cast<int>(s_state.load()));
        return true;
    }
    // 只置状态：扫描要阻塞几秒，留到 wifi_provision_poll() 里做，
    // 主循环先画一帧「扫描中…」。
    s_last_failed = false;
    s_pending_ready = false;
    s_idle_cancel = false;
    s_state = ProvState::Scanning;
    return true;
}

void wifi_provision_stop() {
    // 已经在排队重启时不能撤销：那样设备会永远停在「重启中…」。
    if (s_state.load() != ProvState::Rebooting && s_reboot_timer) {
        esp_timer_stop(s_reboot_timer);
        esp_timer_delete(s_reboot_timer);
        s_reboot_timer = nullptr;
    }
    BackToSta();
}

void wifi_provision_poll() {
    switch (s_state.load()) {
        case ProvState::Scanning:
            StartPortal();
            break;
        case ProvState::Portal:
            if (s_pending_ready.load()) {
                // 先切状态，让「正在连接…」先画一帧，下一帧再真正去连。
                s_state = ProvState::Connecting;
            } else if (s_idle_cancel.exchange(false)) {
                OnIdleTimeout();
            }
            break;
        case ProvState::Connecting:
            TryConnectAndFinish();
            break;
        default:
            break;
    }
}

ProvState wifi_provision_state() { return s_state.load(); }

const char* wifi_provision_ap_ssid() { return s_ap_ssid; }

bool wifi_provision_last_failed() { return s_last_failed.load(); }
