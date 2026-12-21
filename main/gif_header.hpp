#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

constexpr int kGifHeader = 12;
constexpr int kGifGrid = 30;
constexpr int kGifFrameBytes = kGifGrid * kGifGrid * 2;
constexpr int kGifMaxFrames = 12;

// 与 zlib.crc32 / ESP ROM 的 esp_rom_crc32_le 一致。crc 传入上一段的结果，首段传 0。
inline uint32_t GifCrc32(uint32_t crc, const uint8_t* data, size_t len) {
    crc = ~crc;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = -(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

inline int GifUploadBytes(int frames) {
    return 4 + frames * kGifFrameBytes;
}

inline bool GifFramesOk(int frames) {
    return frames >= 1 && frames <= kGifMaxFrames;
}

inline int GifDelayMs(int delay) {
    if (delay < 40) {
        return 40;
    }
    if (delay > 400) {
        return 400;
    }
    return delay;
}

inline void GifFillHeaderCrc(uint8_t hdr[kGifHeader], int frames, int delay, uint32_t crc) {
    memcpy(hdr, "GF30", 4);
    hdr[4] = static_cast<uint8_t>(frames & 0xFF);
    hdr[5] = static_cast<uint8_t>((frames >> 8) & 0xFF);
    hdr[6] = static_cast<uint8_t>(delay & 0xFF);
    hdr[7] = static_cast<uint8_t>((delay >> 8) & 0xFF);
    hdr[8] = static_cast<uint8_t>(crc & 0xFF);
    hdr[9] = static_cast<uint8_t>((crc >> 8) & 0xFF);
    hdr[10] = static_cast<uint8_t>((crc >> 16) & 0xFF);
    hdr[11] = static_cast<uint8_t>((crc >> 24) & 0xFF);
}

inline void GifFillHeader(uint8_t hdr[kGifHeader], int frames, int delay, const uint8_t* payload,
                          size_t len) {
    GifFillHeaderCrc(hdr, frames, delay, GifCrc32(0, payload, len));
}

inline uint32_t GifHeaderCrc(const uint8_t hdr[kGifHeader]) {
    return static_cast<uint32_t>(hdr[8]) | (static_cast<uint32_t>(hdr[9]) << 8) |
           (static_cast<uint32_t>(hdr[10]) << 16) | (static_cast<uint32_t>(hdr[11]) << 24);
}

inline bool GifHeaderOk(const uint8_t hdr[kGifHeader]) {
    if (memcmp(hdr, "GF30", 4) != 0) {
        return false;
    }
    const int frames = hdr[4] | (hdr[5] << 8);
    const int delay = hdr[6] | (hdr[7] << 8);
    return GifFramesOk(frames) && delay >= 40 && delay <= 400;
}
