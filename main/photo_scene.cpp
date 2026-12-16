#include "photo_scene.hpp"

#include "assets.hpp"
#include "display.hpp"
#include "photo240.h"
#include "wifi_config.h"
#include "wifi_time.hpp"

#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_log.h>
#include <esp_mac.h>
#include <esp_partition.h>
#include <esp_rom_crc.h>
#include <esp_timer.h>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>
#include <cstdlib>
#include <cstdio>
#include <cstring>

namespace {

constexpr const char* kTag = "photo";
constexpr int kScale = kScreenW / PHOTO_W;
constexpr int kHeader = 12;
constexpr int kPayload = PHOTO_W * PHOTO_H * 2;
constexpr int kBlob = kHeader + kPayload;
constexpr int64_t kSessionUs = 120LL * 1000000LL;
// 每次轮询都是一次完整 TLS 握手（C3 上几百毫秒 CPU，且优先级高于主循环，
// 握手期间屏幕会定住）。120 秒会话里 1500ms 间隔约 80 次握手，拉到 5000ms 降到约 24 次。
// 服务端 device_session.py 的 last_seen 窗口已同步放宽到 20 秒。
constexpr int kPollMs = 5000;

enum class Mode : uint8_t { Show, Wait, Message };

Mode s_mode = Mode::Show;
// 照片是静态的，画进帧缓冲一次即可。离开、等待、提示都会把屏幕盖掉，回来再画。
std::atomic<bool> s_drawn{false};
char s_code[8] = {};
char s_msg[24] = {};
int64_t s_msg_until = 0;
int64_t s_wait_until = 0;
std::atomic<bool> s_cancel{false};
std::atomic<bool> s_task_busy{false};
TaskHandle_t s_task = nullptr;

bool s_store_failed = false;
// 传图任务擦写分区时，主循环不要同时去读。
std::atomic<bool> s_writing{false};

const esp_partition_t* PhotoPart() {
    return esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "photo");
}

void FillHeader(uint8_t hdr[kHeader], const uint8_t* payload) {
    std::memcpy(hdr, "PH24", 4);
    hdr[4] = static_cast<uint8_t>(PHOTO_W & 0xFF);
    hdr[5] = static_cast<uint8_t>((PHOTO_W >> 8) & 0xFF);
    hdr[6] = static_cast<uint8_t>(PHOTO_H & 0xFF);
    hdr[7] = static_cast<uint8_t>((PHOTO_H >> 8) & 0xFF);
    const uint32_t crc = esp_rom_crc32_le(0, payload, kPayload);
    hdr[8] = static_cast<uint8_t>(crc & 0xFF);
    hdr[9] = static_cast<uint8_t>((crc >> 8) & 0xFF);
    hdr[10] = static_cast<uint8_t>((crc >> 16) & 0xFF);
    hdr[11] = static_cast<uint8_t>((crc >> 24) & 0xFF);
}

uint32_t HeaderCrc(const uint8_t hdr[kHeader]) {
    return static_cast<uint32_t>(hdr[8]) | (static_cast<uint32_t>(hdr[9]) << 8) |
           (static_cast<uint32_t>(hdr[10]) << 16) | (static_cast<uint32_t>(hdr[11]) << 24);
}

bool HeaderOk(const uint8_t hdr[kHeader]) {
    if (std::memcmp(hdr, "PH24", 4) != 0) {
        return false;
    }
    const uint16_t w = static_cast<uint16_t>(hdr[4] | (hdr[5] << 8));
    const uint16_t h = static_cast<uint16_t>(hdr[6] | (hdr[7] << 8));
    return w == PHOTO_W && h == PHOTO_H;
}

// 擦掉分区里的那一张，再写新的。写失败时屏幕上仍是上一张，下次进入按闪存重画。
bool WritePart(const void* data, size_t len) {
    const esp_partition_t* part = PhotoPart();
    if (part == nullptr || part->size < static_cast<size_t>(kBlob) || len > part->size) {
        ESP_LOGE(kTag, "无照片分区");
        return false;
    }
    s_writing = true;
    esp_err_t err = esp_partition_erase_range(part, 0, part->size);
    if (err != ESP_OK) {
        s_writing = false;
        ESP_LOGE(kTag, "擦除照片失败 %s", esp_err_to_name(err));
        return false;
    }
    err = esp_partition_write(part, 0, data, len);
    s_writing = false;
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "写入照片失败 %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

bool SeedDefault() {
    uint8_t hdr[kHeader];
    FillHeader(hdr, reinterpret_cast<const uint8_t*>(photo));
    const esp_partition_t* part = PhotoPart();
    if (part == nullptr || part->size < kBlob) {
        ESP_LOGE(kTag, "无照片分区");
        return false;
    }
    esp_err_t err = esp_partition_erase_range(part, 0, part->size);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "擦除照片失败 %s", esp_err_to_name(err));
        return false;
    }
    err = esp_partition_write(part, 0, hdr, kHeader);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "写入照片失败 %s", esp_err_to_name(err));
        return false;
    }
    err = esp_partition_write(part, kHeader, photo, kPayload);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "写入照片失败 %s", esp_err_to_name(err));
        return false;
    }
    ESP_LOGW(kTag, "已写入出厂照片");
    return true;
}

// 分区是空的或内容损坏时才返回 true，调用方用出厂图补上。
// 读失败时返回 false，避免把已经存好的照片盖掉。
bool SlotNeedsSeed() {
    const esp_partition_t* part = PhotoPart();
    if (part == nullptr || part->size < static_cast<size_t>(kBlob)) {
        return false;
    }
    uint8_t hdr[kHeader];
    if (esp_partition_read(part, 0, hdr, kHeader) != ESP_OK) {
        return false;
    }
    if (!HeaderOk(hdr)) {
        return true;
    }
    uint32_t crc = 0;
    uint8_t buf[512];
    size_t off = 0;
    while (off < static_cast<size_t>(kPayload)) {
        size_t n = static_cast<size_t>(kPayload) - off;
        if (n > sizeof(buf)) {
            n = sizeof(buf);
        }
        if (esp_partition_read(part, kHeader + off, buf, n) != ESP_OK) {
            return false;
        }
        crc = esp_rom_crc32_le(crc, buf, n);
        off += n;
    }
    return crc != HeaderCrc(hdr);
}

void LoadOrSeed() {
    if (!SlotNeedsSeed()) {
        return;
    }
    SeedDefault();
}

void PaintRow(const uint16_t* line, int sy) {
    uint16_t* fb = display_fb();
    for (int s = 0; s < kScale; ++s) {
        const int y = sy * kScale + s;
        uint16_t* out = fb + static_cast<size_t>(y) * kScreenW;
        for (int x = 0; x < kScreenW; ++x) {
            out[x] = line[x / kScale];
        }
    }
}

void DrawPixels(const uint16_t* src) {
    for (int sy = 0; sy < PHOTO_H; ++sy) {
        PaintRow(src + sy * PHOTO_W, sy);
    }
}

// 按行从闪存读进一行缓冲再放大。看照片时不再占那 28KB。
void DrawStored() {
    const esp_partition_t* part = PhotoPart();
    uint8_t hdr[kHeader];
    if (part == nullptr || esp_partition_read(part, 0, hdr, kHeader) != ESP_OK || !HeaderOk(hdr)) {
        DrawPixels(photo);
        s_drawn = true;
        return;
    }
    uint16_t line[PHOTO_W];
    for (int sy = 0; sy < PHOTO_H; ++sy) {
        const size_t off = kHeader + static_cast<size_t>(sy) * PHOTO_W * sizeof(uint16_t);
        if (esp_partition_read(part, off, line, sizeof(line)) != ESP_OK) {
            DrawPixels(photo);
            s_drawn = true;
            return;
        }
        PaintRow(line, sy);
    }
    s_drawn = true;
}

void CenterText(int y, const char* text, int size, uint16_t color) {
    const int w = font_measure(text, size);
    font_draw((kScreenW - w) / 2, y, text, size, color);
}

void FillBlack() {
    uint16_t* fb = display_fb();
    for (int i = 0; i < kScreenW * kScreenH; ++i) {
        fb[i] = 0;
    }
}

void ShowMessage(const char* text, int ms) {
    std::snprintf(s_msg, sizeof(s_msg), "%s", text);
    s_mode = Mode::Message;
    s_msg_until = esp_timer_get_time() + static_cast<int64_t>(ms) * 1000;
}

void DeviceId(char* out, size_t n) {
    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    std::snprintf(out, n, "%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3], mac[4],
                  mac[5]);
}

bool ExtractJsonString(const char* json, const char* key, char* out, size_t out_n) {
    char needle[32];
    std::snprintf(needle, sizeof(needle), "\"%s\"", key);
    const char* p = std::strstr(json, needle);
    if (!p) {
        return false;
    }
    p = std::strchr(p + std::strlen(needle), ':');
    if (!p) {
        return false;
    }
    ++p;
    while (*p == ' ' || *p == '\t') {
        ++p;
    }
    if (*p != '"') {
        return false;
    }
    ++p;
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < out_n) {
        out[i++] = *p++;
    }
    out[i] = 0;
    return i > 0;
}

struct HttpBuf {
    uint8_t* data = nullptr;
    int len = 0;
    int cap = 0;
};

esp_err_t OnHttp(esp_http_client_event_t* evt) {
    if (evt->event_id != HTTP_EVENT_ON_DATA || evt->user_data == nullptr) {
        return ESP_OK;
    }
    auto* buf = static_cast<HttpBuf*>(evt->user_data);
    if (buf->data == nullptr) {
        return ESP_OK;
    }
    if (buf->len + evt->data_len > buf->cap) {
        return ESP_FAIL;
    }
    std::memcpy(buf->data + buf->len, evt->data, evt->data_len);
    buf->len += evt->data_len;
    return ESP_OK;
}

bool HttpExchange(const char* url, esp_http_client_method_t method, const char* body, HttpBuf* buf,
                  int* status_out) {
    esp_http_client_config_t cfg = {};
    cfg.url = url;
    cfg.method = method;
    cfg.timeout_ms = 8000;
    cfg.event_handler = OnHttp;
    cfg.user_data = buf;
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) {
        return false;
    }
    esp_http_client_set_header(client, "User-Agent", "esp32-fished");
    esp_http_client_set_header(client, "x-fished-device", "1");
    if (body != nullptr) {
        esp_http_client_set_header(client, "Content-Type", "application/json");
        esp_http_client_set_post_field(client, body, static_cast<int>(std::strlen(body)));
    }
    const esp_err_t err = esp_http_client_perform(client);
    if (status_out) {
        *status_out = esp_http_client_get_status_code(client);
    }
    esp_http_client_cleanup(client);
    return err == ESP_OK;
}

bool BlobValid(const uint8_t* blob, int len) {
    if (len < kBlob || !HeaderOk(blob)) {
        return false;
    }
    // 头部偏移 8 是小端 CRC32，覆盖其后 kPayload 字节。服务端用 zlib.crc32 生成，
    // esp_rom_crc32_le 与其算法一致（miniz 的 mz_crc32 就是映射到这个 ROM 函数）。
    const uint32_t got = esp_rom_crc32_le(0, blob + kHeader, kPayload);
    if (HeaderCrc(blob) != got) {
        ESP_LOGE(kTag, "crc mismatch want=%08x got=%08x", static_cast<unsigned>(HeaderCrc(blob)),
                 static_cast<unsigned>(got));
        return false;
    }
    return true;
}

bool ParsePh24(const uint8_t* blob, int len) {
    // 取消后才到达的图片直接丢弃，别盖掉闪存里的那一张。
    if (s_cancel.load() || !BlobValid(blob, len) || s_cancel.load()) {
        return false;
    }
    // 先写入闪存。失败时不改屏幕，下次进入仍按闪存里的那张来画。
    if (!WritePart(blob, kBlob)) {
        s_store_failed = true;
        return false;
    }
    s_drawn = false;
    ESP_LOGW(kTag, "照片已写入闪存");
    return true;
}

void CloseSession(const char* code) {
    if (FISH_PHOTO_SERVER[0] == '\0' || code[0] == '\0') {
        return;
    }
    char url[160];
    std::snprintf(url, sizeof(url), "%s/api/tools/photo/device/session/%s/close", FISH_PHOTO_SERVER, code);
    HttpBuf empty;
    int status = 0;
    HttpExchange(url, HTTP_METHOD_POST, nullptr, &empty, &status);
}

void TransferTask(void*) {
    s_task_busy = true;
    s_store_failed = false;
    char id[16] = {};
    DeviceId(id, sizeof(id));

    uint8_t* scratch = static_cast<uint8_t*>(std::malloc(kBlob + 64));
    if (!scratch) {
        ShowMessage("连不上", 2500);
        s_code[0] = 0;
        s_mode = Mode::Message;
        s_task_busy = false;
        s_task = nullptr;
        vTaskDelete(nullptr);
        return;
    }

    char url[192];
    char body[80];
    std::snprintf(url, sizeof(url), "%s/api/tools/photo/device/session", FISH_PHOTO_SERVER);
    std::snprintf(body, sizeof(body), "{\"device_id\":\"%s\"}", id);

    HttpBuf buf{scratch, 0, kBlob + 63};
    scratch[0] = 0;
    int status = 0;
    if (!HttpExchange(url, HTTP_METHOD_POST, body, &buf, &status) || status < 200 || status >= 300) {
        std::free(scratch);
        ShowMessage("连不上", 2500);
        s_code[0] = 0;
        s_task_busy = false;
        s_task = nullptr;
        vTaskDelete(nullptr);
        return;
    }
    scratch[buf.len] = 0;
    char code[8] = {};
    if (!ExtractJsonString(reinterpret_cast<char*>(scratch), "code", code, sizeof(code))) {
        std::free(scratch);
        ShowMessage("连不上", 2500);
        s_code[0] = 0;
        s_task_busy = false;
        s_task = nullptr;
        vTaskDelete(nullptr);
        return;
    }
    // 建会话这几秒里用户可能已经按了取消。photo_cancel() 只置 s_cancel 并把 UI 拉回 Show，
    // 这里若无条件写回 Wait，屏幕和状态灯会重新进等待，下一次短按的语义就乱了。
    if (s_cancel.load()) {
        ESP_LOGW(kTag, "cancelled while opening session, closing %s", code);
        // 先释放再发关闭请求：CloseSession 不碰 scratch，但它是完整的 HTTPS 握手，
        // 手上少压 28.8KB 更稳。这行原本漏了，每次「建会话中取消」都会漏一块堆。
        std::free(scratch);
        CloseSession(code);
        s_code[0] = 0;
        s_task_busy = false;
        s_task = nullptr;
        vTaskDelete(nullptr);
        return;
    }
    std::snprintf(s_code, sizeof(s_code), "%s", code);
    s_mode = Mode::Wait;
    s_wait_until = esp_timer_get_time() + kSessionUs;
    ESP_LOGW(kTag, "session code %s", code);

    bool got = false;
    while (!s_cancel.load() && esp_timer_get_time() < s_wait_until) {
        vTaskDelay(pdMS_TO_TICKS(kPollMs));
        if (s_cancel.load()) {
            break;
        }
        buf.len = 0;
        std::snprintf(url, sizeof(url), "%s/api/tools/photo/device/session/%s", FISH_PHOTO_SERVER, code);
        status = 0;
        if (!HttpExchange(url, HTTP_METHOD_GET, nullptr, &buf, &status) || status < 200 ||
            status >= 300) {
            ESP_LOGW(kTag, "poll http %d", status);
            continue;
        }
        scratch[buf.len] = 0;
        char st[16] = {};
        ExtractJsonString(reinterpret_cast<char*>(scratch), "status", st, sizeof(st));
        ESP_LOGW(kTag, "code %s poll status=%s http=%d len=%d", code, st[0] ? st : "?", status,
                 buf.len);
        // 服务端已结束会话时别空转
        if (std::strcmp(st, "offline") == 0 ||
            std::strstr(reinterpret_cast<char*>(scratch), "会话结束") != nullptr) {
            ESP_LOGE(kTag, "session gone on server");
            break;
        }
        if (std::strcmp(st, "ready") != 0 && std::strstr(reinterpret_cast<char*>(scratch),
                                                         "\"has_image\":true") == nullptr &&
            std::strstr(reinterpret_cast<char*>(scratch), "\"has_image\": true") == nullptr) {
            continue;
        }

        buf.len = 0;
        std::snprintf(url, sizeof(url), "%s/api/tools/photo/device/session/%s/image", FISH_PHOTO_SERVER, code);
        status = 0;
        ESP_LOGW(kTag, "fetching image…");
        if (!HttpExchange(url, HTTP_METHOD_GET, nullptr, &buf, &status) || status != 200) {
            ESP_LOGW(kTag, "image http %d len=%d", status, buf.len);
            continue;
        }
        if (ParsePh24(scratch, buf.len)) {
            got = true;
            ESP_LOGW(kTag, "image ok %d bytes", buf.len);
            break;
        }
        // 短包说明下载被截断（网络抖动），服务端 blob 还在，重下同一份即可。
        // 之前服务端是破坏性读取，这时重试只会拿到 404，整个会话直接作废。
        if (buf.len < kBlob) {
            ESP_LOGW(kTag, "short image %d/%d, retry", buf.len, kBlob);
        } else {
            // 长度对但 CRC 不过 = blob 本身是坏的，重下多少次都一样，直接放弃。
            ESP_LOGE(kTag, "bad image %d bytes, give up", buf.len);
            break;
        }
    }

    std::free(scratch);
    if (s_cancel.load()) {
        CloseSession(code);
        s_code[0] = 0;
        s_mode = Mode::Show;
    } else if (got) {
        // 服务端改成非破坏性读取后，取图不再自动关会话，由设备在拿到并校验通过后显式收尾。
        CloseSession(code);
        s_code[0] = 0;
        s_mode = Mode::Show;
    } else if (s_store_failed) {
        CloseSession(code);
        s_code[0] = 0;
        ShowMessage("保存失败", 2500);
    } else {
        CloseSession(code);
        s_code[0] = 0;
        ShowMessage("已超时", 2500);
    }

    s_task_busy = false;
    s_task = nullptr;
    vTaskDelete(nullptr);
}

struct Commit {
    uint8_t* blob;
    SemaphoreHandle_t done;
    bool ok;
};

void CommitTask(void* arg) {
    auto* job = static_cast<Commit*>(arg);
    FillHeader(job->blob, job->blob + kHeader);
    job->ok = WritePart(job->blob, static_cast<size_t>(kBlob));
    std::free(job->blob);
    job->blob = nullptr;
    if (job->ok) {
        s_drawn = false;
        ShowMessage("已换上", 1600);
        ESP_LOGI(kTag, "手机直接写入照片");
    } else {
        ShowMessage("写入失败", 2500);
        ESP_LOGE(kTag, "手机照片写入失败");
    }
    xSemaphoreGive(job->done);
    vTaskDelete(nullptr);
}

}  // namespace

bool photo_commit_upload(uint8_t* blob) {
    if (blob == nullptr) {
        return false;
    }
    if (s_task_busy.load() || s_writing.load()) {
        std::free(blob);
        return false;
    }
    Commit job{blob, xSemaphoreCreateBinary(), false};
    if (job.done == nullptr) {
        std::free(blob);
        ShowMessage("内存不够", 2500);
        return false;
    }
    if (xTaskCreate(CommitTask, "photo_wr", 8192, &job, 4, nullptr) != pdPASS) {
        std::free(blob);
        vSemaphoreDelete(job.done);
        ShowMessage("内存不够", 2500);
        return false;
    }
    const bool finished = xSemaphoreTake(job.done, pdMS_TO_TICKS(15000)) == pdTRUE;
    const bool ok = finished && job.ok;
    vSemaphoreDelete(job.done);
    return ok;
}

bool photo_waiting() { return s_mode == Mode::Wait; }

void photo_begin_wait() {
    if (s_task_busy.load() || s_mode == Mode::Wait) {
        return;
    }
    if (FISH_PHOTO_SERVER[0] == '\0') {
        ShowMessage("未配置服务器", 2800);
        return;
    }
    // 凭证可能来自 NVS 配网，不能只看编译期 FISH_WIFI_SSID。
    if (!wifi_connected()) {
        ShowMessage("未联网", 2500);
        return;
    }

    s_cancel = false;
    s_code[0] = 0;
    s_mode = Mode::Wait;
    std::snprintf(s_msg, sizeof(s_msg), "等待传图");
    if (xTaskCreate(TransferTask, "photo_xfer", 8192, nullptr, 4, &s_task) != pdPASS) {
        s_task = nullptr;
        s_mode = Mode::Show;
        ShowMessage("连不上", 2500);
    }
}

void photo_on_enter() {
    if (s_task_busy.load()) {
        return;
    }
    LoadOrSeed();
}

void photo_release() {
    s_drawn = false;
}

void photo_cancel() {
    // 立刻退出 Wait，避免 HTTPS 阻塞时 LED/UI 还卡在「等待中」。
    s_cancel = true;
    s_code[0] = 0;
    if (s_mode == Mode::Wait) {
        s_mode = Mode::Show;
    }
}

void photo_frame(float dt_sec) {
    (void)dt_sec;
    const uint16_t label = Rgb565(150, 160, 170);
    const uint16_t white = Rgb565(240, 244, 248);
    const uint16_t gold = Rgb565(230, 190, 110);

    if (s_mode == Mode::Message) {
        s_drawn = false;
        FillBlack();
        CenterText(104, s_msg, 0, white);
        display_flush_full();
        if (esp_timer_get_time() >= s_msg_until) {
            s_mode = Mode::Show;
        }
        return;
    }

    if (s_mode == Mode::Wait) {
        s_drawn = false;
        FillBlack();
        CenterText(48, "等待传图", 0, label);
        if (s_code[0]) {
            CenterText(100, s_code, 2, gold);
        } else {
            CenterText(108, "...", 1, label);
        }
        CenterText(188, "短按取消", 0, label);
        display_flush_full();
        return;
    }

    // 分区正在擦写时先不读，下一帧再画，避免读到一半的数据。
    if (s_writing || s_drawn) {
        return;
    }
    DrawStored();
    display_flush_full();
}
