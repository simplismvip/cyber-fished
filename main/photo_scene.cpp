#include "photo_scene.hpp"

#include "display.hpp"
#include "photo240.h"

namespace {

constexpr int kSrc = PHOTO_W;
constexpr int kScale = kScreenW / kSrc;
constexpr int kScan = 60;

uint8_t s_row[kScreenH];
int s_band = -80;

uint16_t Dim565(uint16_t color, uint8_t k) {
    const uint16_t r = (color >> 11) & 0x1F;
    const uint16_t g = (color >> 5) & 0x3F;
    const uint16_t b = color & 0x1F;
    return static_cast<uint16_t>(((r * k / 255) << 11) | ((g * k / 255) << 5) | (b * k / 255));
}

void BuildRows() {
    for (int y = 0; y < kScreenH; ++y) {
        int m = (y & 1) != 0 ? 255 - kScan * 218 / 255 : 255;
        int d = y - s_band;
        if (d < 0) {
            d = -d;
        }
        if (d < 70) {
            m += (70 - d) * 41 / 70;
        }
        const int e = y < kScreenH / 2 ? y : (kScreenH - 1 - y);
        if (e < 18) {
            m = m * (90 + e * 9) / 240;
        }
        if (m > 255) {
            m = 255;
        } else if (m < 0) {
            m = 0;
        }
        s_row[y] = static_cast<uint8_t>(m);
    }
}

}  // namespace

void photo_frame(float dt_sec) {
    (void)dt_sec;
    BuildRows();
    uint16_t* fb = display_fb();
    for (int sy = 0; sy < kSrc; ++sy) {
        const uint16_t* line = &photo[sy * kSrc];
        for (int s = 0; s < kScale; ++s) {
            const int y = sy * kScale + s;
            const uint8_t k = s_row[y];
            uint16_t* out = fb + y * kScreenW;
            for (int x = 0; x < kScreenW; ++x) {
                out[x] = Dim565(line[x >> 1], k);
            }
        }
    }
    s_band += 2;
    if (s_band > kScreenH + 80) {
        s_band = -80;
    }
    display_flush_full();
}
