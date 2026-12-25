#include "display.hpp"

#include "board_config.h"

#include <esp_heap_caps.h>
#include <esp_lcd_panel_dev.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_st7789.h>
#include <esp_log.h>

#include <driver/spi_master.h>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <cstring>

namespace {

constexpr const char* kTag = "lcd";

extern const uint8_t kBgStart[] asm("_binary_bg_rgb565_start");
extern const uint8_t kBgEnd[] asm("_binary_bg_rgb565_end");
extern const uint8_t kBgDimStart[] asm("_binary_bg_dim_rgb565_start");
extern const uint8_t kBgDimEnd[] asm("_binary_bg_dim_rgb565_end");

// 静态帧缓冲：堆最大连续块被卡在 ~112KiB，115200 分配必失败；堆留给 Wi‑Fi/TLS。
alignas(4) uint16_t s_fb_storage[kScreenW * kScreenH];
uint16_t* s_fb = s_fb_storage;
SemaphoreHandle_t s_flush_done = nullptr;
esp_lcd_panel_handle_t s_panel = nullptr;
int s_dirty_y0 = kScreenH;
int s_dirty_y1 = 0;

bool IRAM_ATTR OnFlushDone(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void* ctx) {
    BaseType_t wake = pdFALSE;
    xSemaphoreGiveFromISR(static_cast<SemaphoreHandle_t>(ctx), &wake);
    return wake == pdTRUE;
}

void WaitFlush() {
    if (xSemaphoreTake(s_flush_done, pdMS_TO_TICKS(1000)) != pdTRUE) {
        ESP_LOGE(kTag, "flush timeout");
    }
}

void FlushSpan(int y0, int y1, bool direct) {
    if (y0 < 0) {
        y0 = 0;
    }
    if (y1 > kScreenH) {
        y1 = kScreenH;
    }
    if (y0 >= y1 || s_panel == nullptr) {
        return;
    }
#if BOARD_LCD_ROTATE_CCW
    if (!direct) {
        y0 = 0;
        y1 = kScreenH;
    }
#endif
    // 统一走 DMA 条带：帧缓冲可放在非 DMA 的 internal/retention，HTTPS 后 DMA 区不够 115KB。
    static uint16_t* strip = nullptr;
    constexpr int kRows = 16;
    if (strip == nullptr) {
        strip = static_cast<uint16_t*>(heap_caps_aligned_alloc(
            4, kRows * kScreenW * sizeof(uint16_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    }
    if (strip == nullptr) {
        ESP_LOGE(kTag, "dma strip alloc failed");
        return;
    }
    for (int y = y0; y < y1; y += kRows) {
        const int n = (y + kRows > y1) ? (y1 - y) : kRows;
        if (direct) {
            // 面板开了左右镜像。直接看屏幕时先左右对调，字才是正的。
            for (int row = 0; row < n; ++row) {
                const uint16_t* src = s_fb + (y + row) * kScreenW;
                for (int x = 0; x < kScreenW; ++x) {
#if BOARD_LCD_MIRROR_X
                    const uint16_t c = src[kScreenW - 1 - x];
#else
                    const uint16_t c = src[x];
#endif
#if BOARD_LCD_LITTLE_ENDIAN
                    strip[row * kScreenW + x] = c;
#else
                    strip[row * kScreenW + x] = static_cast<uint16_t>((c >> 8) | (c << 8));
#endif
                }
            }
        } else {
#if BOARD_LCD_ROTATE_CCW
        // 逆时针 90°：屏幕上的 (x, y) 来自画面里的 (宽-1-y, x)。
        // 局部脏矩形转完会变成另一条边，所以每次都按整屏送出。
        for (int row = 0; row < n; ++row) {
            const int dy = y + row;
            for (int x = 0; x < kScreenW; ++x) {
                const uint16_t c = s_fb[x * kScreenW + (kScreenW - 1 - dy)];
#if BOARD_LCD_LITTLE_ENDIAN
                strip[row * kScreenW + x] = c;
#else
                strip[row * kScreenW + x] = static_cast<uint16_t>((c >> 8) | (c << 8));
#endif
            }
        }
#else
        const uint16_t* src = s_fb + y * kScreenW;
        const int count = n * kScreenW;
#if BOARD_LCD_LITTLE_ENDIAN
        std::memcpy(strip, src, static_cast<size_t>(count) * sizeof(uint16_t));
#else
        for (int i = 0; i < count; ++i) {
            const uint16_t c = src[i];
            strip[i] = static_cast<uint16_t>((c >> 8) | (c << 8));
        }
#endif
#endif
        }
        esp_lcd_panel_draw_bitmap(s_panel, 0, y, kScreenW, y + n, strip);
        WaitFlush();
    }
}

}  // namespace

bool display_init() {
    const size_t fb_bytes = sizeof(s_fb_storage);
    ESP_LOGI(kTag, "static fb %u bytes, heap internal=%u/%u dma_largest=%u retention=%u/%u",
             static_cast<unsigned>(fb_bytes),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(
                 heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_RETENTION)),
             static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_RETENTION)));

    if ((size_t)(kBgEnd - kBgStart) != fb_bytes || (size_t)(kBgDimEnd - kBgDimStart) != fb_bytes) {
        ESP_LOGE(kTag, "background size mismatch");
        return false;
    }

    s_flush_done = xSemaphoreCreateBinary();
    if (s_flush_done == nullptr) {
        return false;
    }

    spi_bus_config_t bus = {};
    bus.mosi_io_num = BOARD_LCD_MOSI;
    bus.miso_io_num = -1;
    bus.sclk_io_num = BOARD_LCD_SCK;
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.max_transfer_sz = static_cast<int>(fb_bytes);
    esp_err_t err = spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "spi init: %s", esp_err_to_name(err));
        return false;
    }

    esp_lcd_panel_io_handle_t io = nullptr;
    esp_lcd_panel_io_spi_config_t io_cfg = {};
    io_cfg.cs_gpio_num = static_cast<gpio_num_t>(BOARD_LCD_CS);
    io_cfg.dc_gpio_num = static_cast<gpio_num_t>(BOARD_LCD_DC);
    io_cfg.spi_mode = 0;
    io_cfg.pclk_hz = BOARD_LCD_PCLK_HZ;
    io_cfg.trans_queue_depth = 2;
    io_cfg.on_color_trans_done = OnFlushDone;
    io_cfg.user_ctx = s_flush_done;
    io_cfg.lcd_cmd_bits = 8;
    io_cfg.lcd_param_bits = 8;
    err = esp_lcd_new_panel_io_spi(SPI2_HOST, &io_cfg, &io);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "panel io: %s", esp_err_to_name(err));
        return false;
    }

    esp_lcd_panel_dev_config_t panel_cfg = {};
    panel_cfg.reset_gpio_num = static_cast<gpio_num_t>(BOARD_LCD_RST);
    panel_cfg.rgb_ele_order = BOARD_LCD_BGR ? LCD_RGB_ELEMENT_ORDER_BGR : LCD_RGB_ELEMENT_ORDER_RGB;
    panel_cfg.data_endian =
        BOARD_LCD_LITTLE_ENDIAN ? LCD_RGB_DATA_ENDIAN_LITTLE : LCD_RGB_DATA_ENDIAN_BIG;
    panel_cfg.bits_per_pixel = 16;

    err = esp_lcd_new_panel_st7789(io, &panel_cfg, &s_panel);
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "st7789: %s", esp_err_to_name(err));
        return false;
    }
    esp_lcd_panel_reset(s_panel);
    esp_lcd_panel_init(s_panel);
    esp_lcd_panel_invert_color(s_panel, BOARD_LCD_INVERT);
    esp_lcd_panel_swap_xy(s_panel, BOARD_LCD_SWAP_XY);
    esp_lcd_panel_mirror(s_panel, BOARD_LCD_MIRROR_X, BOARD_LCD_MIRROR_Y);
    esp_lcd_panel_set_gap(s_panel, BOARD_LCD_X_GAP, BOARD_LCD_Y_GAP);
    esp_lcd_panel_disp_on_off(s_panel, true);

    display_copy_bg(false);
    display_flush_full();
    ESP_LOGI(kTag, "ST7789 %dx%d ready", kScreenW, kScreenH);
    return true;
}

uint16_t* display_fb() { return s_fb; }

void display_copy_bg(bool dim) {
    const uint8_t* src = dim ? kBgDimStart : kBgStart;
    std::memcpy(s_fb, src, kScreenW * kScreenH * sizeof(uint16_t));
}

void display_restore(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) {
        return;
    }
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x + w > kScreenW) {
        w = kScreenW - x;
    }
    if (y + h > kScreenH) {
        h = kScreenH - y;
    }
    if (w <= 0 || h <= 0) {
        return;
    }
    const uint16_t* bg = reinterpret_cast<const uint16_t*>(kBgStart);
    for (int row = 0; row < h; ++row) {
        std::memcpy(s_fb + (y + row) * kScreenW + x, bg + (y + row) * kScreenW + x,
                    static_cast<size_t>(w) * sizeof(uint16_t));
    }
    display_dirty_add(y, h);
}

void display_dirty_reset() {
    s_dirty_y0 = kScreenH;
    s_dirty_y1 = 0;
}

void display_dirty_add(int y, int h) {
    if (h <= 0) {
        return;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (y >= kScreenH) {
        return;
    }
    if (y + h > kScreenH) {
        h = kScreenH - y;
    }
    if (y < s_dirty_y0) {
        s_dirty_y0 = y;
    }
    if (y + h > s_dirty_y1) {
        s_dirty_y1 = y + h;
    }
}

void display_flush_dirty() {
    if (s_dirty_y0 >= s_dirty_y1) {
        return;
    }
#if BOARD_LCD_ROTATE_CCW
    FlushSpan(0, kScreenH, false);
#else
    FlushSpan(s_dirty_y0, s_dirty_y1, false);
#endif
    display_dirty_reset();
}

void display_flush_full() { FlushSpan(0, kScreenH, false); }

void display_flush_direct() { FlushSpan(0, kScreenH, true); }
