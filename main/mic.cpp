#include "mic.hpp"

#include "board_config.h"

#include <driver/gpio.h>
#include <driver/i2s_std.h>
#include <esp_log.h>

#include <cmath>

namespace {

constexpr const char* kTag = "mic";
constexpr int kBuf = 512;
constexpr int kProbeRaw = 800;
// 律动波形不要跟着自动增益掉到很安静。底噪和轻声不该被拉满。
constexpr int kWaveRefMin = 220;

i2s_chan_handle_t s_rx = nullptr;
int16_t s_buf[kBuf];
int s_w = 0;
int s_count = 0;
int s_agc = 48;
int s_frame_peak = 0;
int s_lp = 0;
int s_env = 0;
float s_probe_sec = 0;
int s_probe_peak = 0;
float s_noise_db = 0;
bool s_noise_ready = false;

void NoteNoise(const int16_t* pcm, int n) {
    if (pcm == nullptr || n <= 0) {
        return;
    }
    float sum = 0;
    for (int i = 0; i < n; ++i) {
        sum += static_cast<float>(pcm[i]);
    }
    const float mean = sum / static_cast<float>(n);
    float acc = 0;
    for (int i = 0; i < n; ++i) {
        const float x = (static_cast<float>(pcm[i]) - mean) / 32768.0f;
        acc += x * x;
    }
    float rms = std::sqrt(acc / static_cast<float>(n));
    if (rms < 1.0e-6f) {
        rms = 1.0e-6f;
    }
    float db = 20.0f * std::log10(rms) + 108.0f;
    if (db < 0.0f) {
        db = 0.0f;
    }
    if (db > 120.0f) {
        db = 120.0f;
    }
    s_noise_db = db;
    s_noise_ready = true;
}

enum class Mode { Idle, Probe, Live, Absent };
Mode s_mode = Mode::Idle;

void Push(int16_t sample) {
    s_buf[s_w] = sample;
    s_w = (s_w + 1) & (kBuf - 1);
    if (s_count < kBuf) {
        ++s_count;
    }
    const int a = sample < 0 ? -sample : sample;
    if (a > s_frame_peak) {
        s_frame_peak = a;
    }
    s_lp += (sample - s_lp) >> 4;
    const int bass = s_lp < 0 ? -s_lp : s_lp;
    if (bass > s_env) {
        s_env += (bass - s_env) >> 2;
    } else {
        s_env -= (s_env - bass) >> 6;
    }
}

void Stop() {
    if (s_rx == nullptr) {
        return;
    }
    i2s_channel_disable(s_rx);
    i2s_del_channel(s_rx);
    s_rx = nullptr;
}

bool Start() {
    if (s_rx != nullptr) {
        return true;
    }
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    if (i2s_new_channel(&chan_cfg, nullptr, &s_rx) != ESP_OK) {
        s_rx = nullptr;
        return false;
    }
    i2s_std_clk_config_t clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(16000);
    i2s_std_slot_config_t slot_cfg =
        I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
    slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_32BIT;
    i2s_std_config_t std_cfg = {
        .clk_cfg = clk_cfg,
        .slot_cfg = slot_cfg,
        .gpio_cfg =
            {
                .mclk = I2S_GPIO_UNUSED,
                .bclk = static_cast<gpio_num_t>(BOARD_MIC_SCK_GPIO),
                .ws = static_cast<gpio_num_t>(BOARD_MIC_WS_GPIO),
                .dout = I2S_GPIO_UNUSED,
                .din = static_cast<gpio_num_t>(BOARD_MIC_SD_GPIO),
                .invert_flags = {},
            },
    };
    if (i2s_channel_init_std_mode(s_rx, &std_cfg) != ESP_OK || i2s_channel_enable(s_rx) != ESP_OK) {
        i2s_del_channel(s_rx);
        s_rx = nullptr;
        return false;
    }
    // 空贴时数据线被拉低，读出来接近 0。麦克风在的话静音也有底噪。
    gpio_set_pull_mode(static_cast<gpio_num_t>(BOARD_MIC_SD_GPIO), GPIO_PULLDOWN_ONLY);
    return true;
}

void Drain() {
    int32_t raw[128];
    for (int nread = 0; nread < 8; ++nread) {
        size_t bytes = 0;
        const esp_err_t err = i2s_channel_read(s_rx, raw, sizeof(raw), &bytes, 0);
        if (err != ESP_OK || bytes < sizeof(int32_t) * 2) {
            break;
        }
        const int frames = static_cast<int>(bytes / sizeof(int32_t) / 2);
        int16_t hop[64];
        int hop_n = 0;
        for (int i = 0; i < frames; ++i) {
            const int32_t left = raw[i * 2];
            const int abs_left = left < 0 ? -left : left;
            if (abs_left > s_probe_peak) {
                s_probe_peak = abs_left;
            }
            // 24 位数据在 32 位槽的高位。
            int sample = left >> 16;
            if (sample > 32767) {
                sample = 32767;
            } else if (sample < -32768) {
                sample = -32768;
            }
            const int16_t pcm = static_cast<int16_t>(sample);
            if (hop_n < 64) {
                hop[hop_n++] = pcm;
            }
            Push(pcm);
        }
        NoteNoise(hop, hop_n);
    }
    if (s_frame_peak > s_agc) {
        s_agc = s_frame_peak;
    } else {
        s_agc = s_agc * 250 / 256;
    }
    if (s_agc < 48) {
        s_agc = 48;
    }
    s_frame_peak = 0;
}

}  // namespace

void mic_on_enter() {
    Stop();
    s_w = 0;
    s_count = 0;
    s_agc = 48;
    s_frame_peak = 0;
    s_lp = 0;
    s_env = 0;
    s_probe_sec = 0;
    s_probe_peak = 0;
    if (Start()) {
        s_mode = Mode::Probe;
    } else {
        s_mode = Mode::Absent;
        ESP_LOGW(kTag, "I2S 启动失败，律动条用鼓点");
    }
}

void mic_poll(float dt_sec) {
    if (s_mode != Mode::Probe && s_mode != Mode::Live) {
        return;
    }
    Drain();
    if (s_mode != Mode::Probe) {
        return;
    }
    s_probe_sec += dt_sec;
    if (s_probe_sec < 0.2f) {
        return;
    }
    if (s_probe_peak >= kProbeRaw) {
        s_mode = Mode::Live;
        ESP_LOGI(kTag, "麦克风在线 peak=%d", s_probe_peak);
    } else {
        s_mode = Mode::Absent;
        Stop();
        ESP_LOGI(kTag, "未检测到麦克风 peak=%d，律动条用鼓点", s_probe_peak);
    }
}

void mic_release() {
    Stop();
    s_mode = Mode::Idle;
    s_noise_ready = false;
}

bool mic_live() {
    return s_mode == Mode::Live;
}

void mic_wave(int16_t* dst, int n) {
    if (n <= 0) {
        return;
    }
    int span = s_count;
    if (span > 480) {
        span = 480;
    }
    if (span < n) {
        for (int i = 0; i < n; ++i) {
            dst[i] = 0;
        }
        return;
    }
    const int step = span / n;
    int index = s_w - span;
    for (int i = 0; i < n; ++i) {
        const int16_t sample = s_buf[(index + i * step) & (kBuf - 1)];
        int ref = s_agc;
        if (ref < kWaveRefMin) {
            ref = kWaveRefMin;
        }
        int v = sample * 127 / ref;
        if (v > 127) {
            v = 127;
        } else if (v < -127) {
            v = -127;
        }
        dst[i] = static_cast<int16_t>(v);
    }
}

bool mic_noise_ready() { return s_noise_ready; }

float mic_noise_db() { return s_noise_db; }

int mic_beat() {
    int beat = s_env * 255 / s_agc;
    if (beat > 255) {
        beat = 255;
    }
    if (beat < 0) {
        beat = 0;
    }
    return beat;
}
