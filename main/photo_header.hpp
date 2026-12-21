#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

constexpr int kPhotoHeader = 12;
constexpr int kPhotoW = 120;
constexpr int kPhotoH = 120;
constexpr int kPhotoPayload = kPhotoW * kPhotoH * 2;

// 与 zlib.crc32 / ESP ROM 的 esp_rom_crc32_le 一致。crc 传入上一段的结果，首段传 0。
inline uint32_t PhotoCrc32(uint32_t crc, const uint8_t* data, size_t len) {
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

inline void PhotoFillHeaderCrc(uint8_t hdr[kPhotoHeader], uint32_t crc) {
    memcpy(hdr, "PH24", 4);
    hdr[4] = static_cast<uint8_t>(kPhotoW & 0xFF);
    hdr[5] = static_cast<uint8_t>((kPhotoW >> 8) & 0xFF);
    hdr[6] = static_cast<uint8_t>(kPhotoH & 0xFF);
    hdr[7] = static_cast<uint8_t>((kPhotoH >> 8) & 0xFF);
    hdr[8] = static_cast<uint8_t>(crc & 0xFF);
    hdr[9] = static_cast<uint8_t>((crc >> 8) & 0xFF);
    hdr[10] = static_cast<uint8_t>((crc >> 16) & 0xFF);
    hdr[11] = static_cast<uint8_t>((crc >> 24) & 0xFF);
}

inline void PhotoFillHeader(uint8_t hdr[kPhotoHeader], const uint8_t* payload, size_t len) {
    PhotoFillHeaderCrc(hdr, PhotoCrc32(0, payload, len));
}

inline uint32_t PhotoHeaderCrc(const uint8_t hdr[kPhotoHeader]) {
    return static_cast<uint32_t>(hdr[8]) | (static_cast<uint32_t>(hdr[9]) << 8) |
           (static_cast<uint32_t>(hdr[10]) << 16) | (static_cast<uint32_t>(hdr[11]) << 24);
}

inline bool PhotoHeaderOk(const uint8_t hdr[kPhotoHeader]) {
    if (memcmp(hdr, "PH24", 4) != 0) {
        return false;
    }
    const uint16_t w = static_cast<uint16_t>(hdr[4] | (hdr[5] << 8));
    const uint16_t h = static_cast<uint16_t>(hdr[6] | (hdr[7] << 8));
    return w == kPhotoW && h == kPhotoH;
}
