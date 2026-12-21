#include "photo_scene.hpp"

#include "assets.hpp"
#include "display.hpp"
#include "photo240.h"
#include "photo_header.hpp"

#include <esp_log.h>
#include <esp_partition.h>
#include <esp_timer.h>

#include <atomic>
#include <cstdio>
#include <cstring>

namespace {

constexpr const char* kTag = "photo";
constexpr int kScale = kScreenW / PHOTO_W;
constexpr int kHeader = kPhotoHeader;
constexpr int kPayload = kPhotoPayload;
constexpr int kBlob = kHeader + kPayload;

enum class Mode : uint8_t { Show, Message };

Mode s_mode = Mode::Show;
// 照片是静态的，画进帧缓冲一次即可。离开、写入、提示都会把屏幕盖掉，回来再画。
std::atomic<bool> s_drawn{false};
char s_msg[24] = {};
int64_t s_msg_until = 0;

// 传图擦写分区时，主循环不要同时去读。
std::atomic<bool> s_writing{false};
uint32_t s_store_crc = 0;
size_t s_store_got = 0;

const esp_partition_t* PhotoPart() {
    return esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "photo");
}

void ShowMessage(const char* text, int ms) {
    std::snprintf(s_msg, sizeof(s_msg), "%s", text);
    s_mode = Mode::Message;
    s_msg_until = esp_timer_get_time() + static_cast<int64_t>(ms) * 1000;
}

bool SeedDefault() {
    uint8_t hdr[kHeader];
    PhotoFillHeader(hdr, reinterpret_cast<const uint8_t*>(photo), kPayload);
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
    if (!PhotoHeaderOk(hdr)) {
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
        crc = PhotoCrc32(crc, buf, n);
        off += n;
    }
    return crc != PhotoHeaderCrc(hdr);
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
    if (part == nullptr || esp_partition_read(part, 0, hdr, kHeader) != ESP_OK || !PhotoHeaderOk(hdr)) {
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

}  // namespace

bool photo_store_begin() {
    if (s_writing.load()) {
        return false;
    }
    const esp_partition_t* part = PhotoPart();
    if (part == nullptr || part->size < static_cast<size_t>(kBlob)) {
        ESP_LOGE(kTag, "无照片分区");
        return false;
    }
    s_writing = true;
    s_store_crc = 0;
    s_store_got = 0;
    s_drawn = false;
    const esp_err_t err = esp_partition_erase_range(part, 0, part->size);
    if (err != ESP_OK) {
        s_writing = false;
        ESP_LOGE(kTag, "擦除照片失败 %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

bool photo_store_write(size_t offset, const uint8_t* data, size_t len) {
    if (!s_writing.load() || data == nullptr || offset != s_store_got ||
        offset + len > static_cast<size_t>(kPayload)) {
        return false;
    }
    const esp_partition_t* part = PhotoPart();
    if (part == nullptr) {
        return false;
    }
    const esp_err_t err = esp_partition_write(part, kHeader + offset, data, len);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "写入照片失败 %s", esp_err_to_name(err));
        return false;
    }
    s_store_crc = PhotoCrc32(s_store_crc, data, len);
    s_store_got += len;
    return true;
}

bool photo_store_finish() {
    if (!s_writing.load() || s_store_got != static_cast<size_t>(kPayload)) {
        return false;
    }
    const esp_partition_t* part = PhotoPart();
    uint8_t hdr[kHeader];
    PhotoFillHeaderCrc(hdr, s_store_crc);
    const esp_err_t err = part == nullptr ? ESP_ERR_NOT_FOUND : esp_partition_write(part, 0, hdr, kHeader);
    s_writing = false;
    s_drawn = false;
    if (err != ESP_OK) {
        ShowMessage("写入失败", 2500);
        ESP_LOGE(kTag, "写入照片失败 %s", esp_err_to_name(err));
        return false;
    }
    ShowMessage("已换上", 1600);
    ESP_LOGI(kTag, "照片已写入闪存");
    return true;
}

void photo_store_abort() {
    if (!s_writing.load()) {
        return;
    }
    s_writing = false;
    s_drawn = false;
    s_store_crc = 0;
    s_store_got = 0;
}

void photo_on_enter() { LoadOrSeed(); }

void photo_release() { s_drawn = false; }

void photo_frame(float dt_sec) {
    (void)dt_sec;
    const uint16_t white = Rgb565(240, 244, 248);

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

    // 分区正在擦写时先不读，下一帧再画，避免读到一半的数据。
    if (s_writing || s_drawn) {
        return;
    }
    DrawStored();
    display_flush_full();
}
