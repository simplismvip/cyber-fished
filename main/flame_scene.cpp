#include "flame_scene.hpp"

#include "display.hpp"

#include <cstdlib>
#include <cstring>

namespace {

constexpr int kFireW = 40;
constexpr int kFireH = 30;
constexpr int kFireN = kFireW * kFireH;
constexpr int kCtrlN = 8;
constexpr int kScale = 5;
constexpr int kCooling = 20;
constexpr int kSparking = 230;

uint8_t* s_heat = nullptr;
uint8_t* s_pal = nullptr;  // [256][3] 展平
uint8_t s_ctrl[kCtrlN];
uint8_t s_ctrl_target[kCtrlN];
uint8_t s_base_col[kFireW];
uint8_t s_env_tick = 0;
uint32_t s_rng = 0x9E3779B9u;
bool s_ready = false;
int s_wind_tick = 0;

bool EnsureBuf() {
    if (s_heat != nullptr) {
        return true;
    }
    s_heat = static_cast<uint8_t*>(std::malloc(kFireN));
    s_pal = static_cast<uint8_t*>(std::malloc(256 * 3));
    return s_heat && s_pal;
}

uint8_t Rnd8() {
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return static_cast<uint8_t>(s_rng >> 16);
}

void PaletteInit() {
    static const uint8_t kStops[6][3] = {
        {0, 0, 0},
        {48, 0, 0},
        {160, 24, 0},
        {255, 82, 0},
        {255, 172, 24},
        {255, 244, 168},
    };
    for (int i = 0; i < 256; ++i) {
        const int a = (i * 5) / 255;
        const int b = a < 5 ? a + 1 : 5;
        const int t = (i * 5) % 256;
        for (int c = 0; c < 3; ++c) {
            s_pal[i * 3 + c] =
                static_cast<uint8_t>(kStops[a][c] + (static_cast<int>(kStops[b][c]) - kStops[a][c]) * t / 256);
        }
    }
}

void FireInit() {
    std::memset(s_heat, 0, kFireN);
    for (int i = 0; i < kCtrlN; ++i) {
        s_ctrl[i] = static_cast<uint8_t>(70 + (Rnd8() % 160));
        s_ctrl_target[i] = s_ctrl[i];
    }
    s_env_tick = 0;
    PaletteInit();
    s_ready = true;
}

void FireEnvelope() {
    s_env_tick = static_cast<uint8_t>(s_env_tick + 1);
    if ((s_env_tick % 8) == 0) {
        for (int k = 0; k < 2; ++k) {
            s_ctrl_target[Rnd8() % kCtrlN] = static_cast<uint8_t>(60 + (Rnd8() % 196));
        }
        for (int k = 0; k < kCtrlN; ++k) {
            s_ctrl[k] = static_cast<uint8_t>(s_ctrl[k] + ((static_cast<int>(s_ctrl_target[k]) - s_ctrl[k]) >> 3));
        }
    }
    for (int x = 0; x < kFireW; ++x) {
        const int seg = (x * kCtrlN) / kFireW;
        const int nxt = (seg + 1 >= kCtrlN) ? 0 : seg + 1;
        const int t = ((x * kCtrlN) % kFireW) * 256 / kFireW;
        s_base_col[x] = static_cast<uint8_t>(((s_ctrl[seg] * (256 - t) + s_ctrl[nxt] * t) >> 8));
    }
}

void Ignite(int y, int chance, int keep) {
    const int base = y * kFireW;
    for (int x = 0; x < kFireW; ++x) {
        if (Rnd8() >= chance) {
            continue;
        }
        int v = static_cast<int>(s_base_col[x]) * keep / 3;
        if (y == kFireH - 1) {
            v += Rnd8() >> 3;
        }
        if (v > 255) {
            v = 255;
        }
        if (s_heat[base + x] < v) {
            s_heat[base + x] = static_cast<uint8_t>(v);
        }
    }
}

void FireStep(int wind) {
    const int cool_step = (kCooling * 10) / kFireH + 2;
    for (int i = 0; i < kFireN; ++i) {
        const uint8_t loss = static_cast<uint8_t>(Rnd8() % cool_step);
        s_heat[i] = s_heat[i] > loss ? static_cast<uint8_t>(s_heat[i] - loss) : 0;
    }

    const int shift = wind;
    for (int y = 0; y < kFireH - 1; ++y) {
        const int below = (y + 1) * kFireW;
        const int cur = y * kFireW;
        for (int x = 0; x < kFireW; ++x) {
            int nx = x + shift;
            if (nx < 0) {
                nx += kFireW;
            }
            if (nx >= kFireW) {
                nx -= kFireW;
            }
            const int left = nx == 0 ? kFireW - 1 : nx - 1;
            const int right = nx == kFireW - 1 ? 0 : nx + 1;
            s_heat[cur + x] = static_cast<uint8_t>((s_heat[below + nx] * 4 + s_heat[below + left] + s_heat[below + right]) / 6);
        }
    }

    FireEnvelope();
    Ignite(kFireH - 1, kSparking, 3);
    Ignite(kFireH - 2, 170, 2);
    Ignite(kFireH - 3, 90, 1);
}

void BlitFire() {
    uint16_t* fb = display_fb();
    const int ox = (kScreenW - kFireW * kScale) / 2;
    const int oy = kScreenH - kFireH * kScale - 16;
    for (int y = 0; y < kFireH; ++y) {
        for (int x = 0; x < kFireW; ++x) {
            const uint8_t* rgb = s_pal + static_cast<size_t>(s_heat[y * kFireW + x]) * 3;
            if (rgb[0] == 0 && rgb[1] == 0 && rgb[2] == 0) {
                continue;
            }
            const uint16_t color = Rgb565(rgb[0], rgb[1], rgb[2]);
            const int x0 = ox + x * kScale;
            const int y0 = oy + y * kScale;
            for (int row = 0; row < kScale; ++row) {
                uint16_t* dst = fb + (y0 + row) * kScreenW + x0;
                for (int col = 0; col < kScale; ++col) {
                    dst[col] = color;
                }
            }
        }
    }
}

}  // namespace

void flame_frame(float dt_sec) {
    if (!EnsureBuf()) {
        return;
    }
    (void)dt_sec;
    if (!s_ready) {
        FireInit();
    }
    s_wind_tick += 1;
    const int phase = s_wind_tick % 180;
    const int wind = phase < 8 ? -1 : (phase >= 172 ? 1 : 0);
    display_copy_bg(true);
    FireStep(wind);
    BlitFire();
    display_flush_full();
}
