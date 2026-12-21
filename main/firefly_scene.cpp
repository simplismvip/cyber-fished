#include "firefly_scene.hpp"

#include "display.hpp"
#include "gif_header.hpp"

#include <esp_log.h>
#include <esp_partition.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace {

constexpr const char* kTag = "gif";
constexpr int kGrid = kGifGrid;
constexpr int kPix = 6;
constexpr int kOrigin = (kScreenW - kGrid * kPix) / 2;
constexpr int kCells = kGrid * kGrid;
constexpr int kFrameBytes = kGifFrameBytes;
constexpr int kHead = kGifHeader;
constexpr int kBuiltin = 8;
constexpr float kBuiltinHold = 0.09f;

extern const uint8_t gif001_start[] asm("_binary_gif001_bin_start");
extern const uint8_t gif001_end[] asm("_binary_gif001_bin_end");

int s_frame = 0;
float s_hold = 0;
bool s_drawn = false;
bool s_probed = false;
bool s_store = false;
int s_store_frames = 0;
float s_store_hold = kBuiltinHold;
std::atomic<bool> s_writing{false};
int s_store_delay = 90;
uint32_t s_store_crc = 0;
size_t s_store_got = 0;
size_t s_store_need = 0;

const esp_partition_t* GifPart() {
    return esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "gif");
}

bool ReadStore() {
    s_store = false;
    const esp_partition_t* part = GifPart();
    if (part == nullptr || part->size < static_cast<size_t>(kHead + kFrameBytes)) {
        return false;
    }
    uint8_t hdr[kHead];
    if (esp_partition_read(part, 0, hdr, sizeof(hdr)) != ESP_OK || !GifHeaderOk(hdr)) {
        return false;
    }
    const int frames = hdr[4] | (hdr[5] << 8);
    const int delay = hdr[6] | (hdr[7] << 8);
    uint32_t got = 0;
    uint8_t buf[256];
    size_t left = static_cast<size_t>(frames) * kFrameBytes;
    size_t off = kHead;
    while (left > 0) {
        const size_t n = left > sizeof(buf) ? sizeof(buf) : left;
        if (esp_partition_read(part, off, buf, n) != ESP_OK) {
            return false;
        }
        got = GifCrc32(got, buf, n);
        off += n;
        left -= n;
    }
    if (got != GifHeaderCrc(hdr)) {
        return false;
    }
    s_store_frames = frames;
    s_store_hold = static_cast<float>(delay) / 1000.0f;
    s_store = true;
    return true;
}

void Blit(const uint16_t* src) {
    uint16_t* fb = display_fb();
    std::memset(fb, 0, static_cast<size_t>(kScreenW * kScreenH) * sizeof(uint16_t));
    for (int sy = 0; sy < kGrid; ++sy) {
        const uint16_t* row = src + sy * kGrid;
        for (int rep = 0; rep < kPix; ++rep) {
            uint16_t* out = fb + static_cast<size_t>(kOrigin + sy * kPix + rep) * kScreenW + kOrigin;
            for (int sx = 0; sx < kGrid; ++sx) {
                const uint16_t color = row[sx];
                uint16_t* cell = out + sx * kPix;
                for (int rx = 0; rx < kPix; ++rx) {
                    cell[rx] = color;
                }
            }
        }
    }
}

bool Frame(int index, uint16_t* dst) {
    if (s_store) {
        const esp_partition_t* part = GifPart();
        if (part == nullptr || s_writing.load()) {
            return false;
        }
        const size_t off = kHead + static_cast<size_t>(index) * kFrameBytes;
        return esp_partition_read(part, off, dst, kFrameBytes) == ESP_OK;
    }
    if (gif001_end - gif001_start < kBuiltin * kFrameBytes) {
        return false;
    }
    std::memcpy(dst, gif001_start + static_cast<size_t>(index) * kFrameBytes, kFrameBytes);
    return true;
}

}  // namespace

bool firefly_store_begin(int frames, int delay) {
    delay = GifDelayMs(delay);
    if (!GifFramesOk(frames) || s_writing.load()) {
        return false;
    }
    const esp_partition_t* part = GifPart();
    if (part == nullptr || part->size < static_cast<size_t>(kHead + frames * kFrameBytes)) {
        ESP_LOGE(kTag, "无动图分区");
        return false;
    }
    s_writing = true;
    s_store = false;
    s_store_frames = frames;
    s_store_delay = delay;
    s_store_crc = 0;
    s_store_got = 0;
    s_store_need = static_cast<size_t>(frames) * kFrameBytes;
    s_drawn = false;
    const esp_err_t err = esp_partition_erase_range(part, 0, part->size);
    if (err != ESP_OK) {
        s_writing = false;
        ESP_LOGE(kTag, "擦除动图失败 %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

bool firefly_store_write(size_t offset, const uint8_t* data, size_t len) {
    if (!s_writing.load() || data == nullptr || offset != s_store_got || offset + len > s_store_need) {
        return false;
    }
    const esp_partition_t* part = GifPart();
    if (part == nullptr) {
        return false;
    }
    const esp_err_t err = esp_partition_write(part, kHead + offset, data, len);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "写入动图失败 %s", esp_err_to_name(err));
        return false;
    }
    s_store_crc = GifCrc32(s_store_crc, data, len);
    s_store_got += len;
    return true;
}

bool firefly_store_finish() {
    if (!s_writing.load() || s_store_got != s_store_need) {
        return false;
    }
    const esp_partition_t* part = GifPart();
    uint8_t hdr[kHead];
    GifFillHeaderCrc(hdr, s_store_frames, s_store_delay, s_store_crc);
    const esp_err_t err = part == nullptr ? ESP_ERR_NOT_FOUND : esp_partition_write(part, 0, hdr, kHead);
    s_writing = false;
    s_drawn = false;
    s_frame = 0;
    s_hold = 0;
    s_probed = true;
    if (err != ESP_OK) {
        s_store = false;
        ESP_LOGE(kTag, "写入动图失败 %s", esp_err_to_name(err));
        return false;
    }
    s_store_hold = static_cast<float>(s_store_delay) / 1000.0f;
    s_store = true;
    ESP_LOGI(kTag, "动图已写入闪存");
    return true;
}

void firefly_store_abort() {
    if (!s_writing.load()) {
        return;
    }
    s_writing = false;
    s_store = false;
    s_drawn = false;
    s_store_crc = 0;
    s_store_got = 0;
    s_store_need = 0;
    s_probed = true;
}

void firefly_frame(float dt_sec) {
    if (!s_probed && !s_writing.load()) {
        ReadStore();
        s_probed = true;
    }
    if (dt_sec < 0) {
        dt_sec = 0;
    }
    if (dt_sec > 0.1f) {
        dt_sec = 0.1f;
    }
    const int count = s_store ? s_store_frames : kBuiltin;
    const float hold = s_store ? s_store_hold : kBuiltinHold;
    s_hold += dt_sec;
    while (s_hold >= hold) {
        s_hold -= hold;
        s_frame = (s_frame + 1) % count;
        s_drawn = false;
    }
    if (s_drawn || s_writing.load()) {
        return;
    }
    static uint16_t pix[kCells];
    if (s_frame < 0 || s_frame >= count || !Frame(s_frame, pix)) {
        return;
    }
    Blit(pix);
    display_flush_full();
    s_drawn = true;
}
