#pragma once

#include <stdint.h>

// 用户选脸的颜色。边框跟着变暗，深色脸则反过来提亮，避免和黑底糊在一起。
inline uint8_t MochiScale(uint8_t c, int num, int den) {
    const int v = static_cast<int>(c) * num / den;
    if (v < 0) {
        return 0;
    }
    if (v > 255) {
        return 255;
    }
    return static_cast<uint8_t>(v);
}

inline uint8_t MochiLift(uint8_t c) {
    return static_cast<uint8_t>(c + (255 - c) * 45 / 100);
}

inline void MochiOutline(uint8_t r, uint8_t g, uint8_t b, uint8_t* out_r, uint8_t* out_g, uint8_t* out_b) {
    const int luma = (static_cast<int>(r) * 3 + static_cast<int>(g) * 4 + static_cast<int>(b)) / 8;
    if (luma < 70) {
        *out_r = MochiLift(r);
        *out_g = MochiLift(g);
        *out_b = MochiLift(b);
        return;
    }
    *out_r = MochiScale(r, 54, 100);
    *out_g = MochiScale(g, 55, 100);
    *out_b = MochiScale(b, 52, 100);
}

inline void MochiBlush(uint8_t r, uint8_t g, uint8_t b, uint8_t* out_r, uint8_t* out_g, uint8_t* out_b) {
    const int red = static_cast<int>(r) * 90 / 100 + 10;
    *out_r = static_cast<uint8_t>(red > 255 ? 255 : red);
    *out_g = MochiScale(g, 71, 100);
    *out_b = MochiScale(b, 71, 100);
}
