#include "firefly_scene.hpp"

#include "display.hpp"

#include <esp_partition.h>
#include <esp_rom_crc.h>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace {

constexpr int kGrid = 30;
constexpr int kPix = 6;
constexpr int kOrigin = (kScreenW - kGrid * kPix) / 2;
constexpr int kCells = kGrid * kGrid;
constexpr int kFrameBytes = kCells * 2;
constexpr int kMaxFrames = 12;
constexpr int kHead = 12;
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
    if (esp_partition_read(part, 0, hdr, sizeof(hdr)) != ESP_OK || std::memcmp(hdr, "GF30", 4) != 0) {
        return false;
    }
    const int frames = hdr[4] | (hdr[5] << 8);
    const int delay = hdr[6] | (hdr[7] << 8);
    const uint32_t crc = static_cast<uint32_t>(hdr[8]) | (static_cast<uint32_t>(hdr[9]) << 8) |
                         (static_cast<uint32_t>(hdr[10]) << 16) | (static_cast<uint32_t>(hdr[11]) << 24);
    if (frames < 1 || frames > kMaxFrames || delay < 40 || delay > 400) {
        return false;
    }
    uint32_t got = 0;
    uint8_t buf[256];
    size_t left = static_cast<size_t>(frames) * kFrameBytes;
    size_t off = kHead;
    while (left > 0) {
        const size_t n = left > sizeof(buf) ? sizeof(buf) : left;
        if (esp_partition_read(part, off, buf, n) != ESP_OK) {
            return false;
        }
        got = esp_rom_crc32_le(got, buf, n);
        off += n;
        left -= n;
    }
    if (got != crc) {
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

struct Job {
    uint8_t* blob;
    int frames;
    int delay;
    SemaphoreHandle_t done;
    bool ok;
};

void WriteTask(void* arg) {
    auto* job = static_cast<Job*>(arg);
    const esp_partition_t* part = GifPart();
    job->ok = false;
    if (part != nullptr && part->size >= static_cast<size_t>(kHead + job->frames * kFrameBytes)) {
        s_writing = true;
        const uint8_t* pixels = job->blob + 4;
        const size_t nbytes = static_cast<size_t>(job->frames) * kFrameBytes;
        const uint32_t crc = esp_rom_crc32_le(0, pixels, nbytes);
        uint8_t hdr[kHead] = {'G', 'F', '3', '0', static_cast<uint8_t>(job->frames),
                              static_cast<uint8_t>(job->frames >> 8), static_cast<uint8_t>(job->delay),
                              static_cast<uint8_t>(job->delay >> 8), static_cast<uint8_t>(crc),
                              static_cast<uint8_t>(crc >> 8), static_cast<uint8_t>(crc >> 16),
                              static_cast<uint8_t>(crc >> 24)};
        if (esp_partition_erase_range(part, 0, part->size) == ESP_OK &&
            esp_partition_write(part, 0, hdr, sizeof(hdr)) == ESP_OK &&
            esp_partition_write(part, kHead, pixels, nbytes) == ESP_OK) {
            s_store_frames = job->frames;
            s_store_hold = static_cast<float>(job->delay) / 1000.0f;
            s_store = true;
            s_frame = 0;
            s_hold = 0;
            s_drawn = false;
            job->ok = true;
        }
        s_writing = false;
    }
    std::free(job->blob);
    xSemaphoreGive(job->done);
    vTaskDelete(nullptr);
}

}  // namespace

bool firefly_commit_upload(uint8_t* blob, int len) {
    if (blob == nullptr || len < 4 + kFrameBytes) {
        std::free(blob);
        return false;
    }
    const int frames = blob[0] | (blob[1] << 8);
    int delay = blob[2] | (blob[3] << 8);
    if (delay < 40) {
        delay = 40;
    }
    if (delay > 400) {
        delay = 400;
    }
    if (frames < 1 || frames > kMaxFrames || len != 4 + frames * kFrameBytes || s_writing.load()) {
        std::free(blob);
        return false;
    }
    Job job{blob, frames, delay, xSemaphoreCreateBinary(), false};
    if (job.done == nullptr || xTaskCreate(WriteTask, "gif_wr", 8192, &job, 4, nullptr) != pdPASS) {
        std::free(blob);
        if (job.done != nullptr) {
            vSemaphoreDelete(job.done);
        }
        return false;
    }
    const bool finished = xSemaphoreTake(job.done, pdMS_TO_TICKS(8000)) == pdTRUE;
    const bool ok = finished && job.ok;
    vSemaphoreDelete(job.done);
    return ok;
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
