#pragma once

#include <stdint.h>

constexpr int kScreenW = 240;
constexpr int kScreenH = 240;

constexpr uint16_t Rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

bool display_init();
uint16_t* display_fb();

void display_copy_bg(bool dim);
void display_restore(int x, int y, int w, int h);

void display_dirty_reset();
void display_dirty_add(int y, int h);
void display_flush_dirty();
void display_flush_full();
// 给直接看屏幕的画面用：不做棱镜预旋转，并抵消面板的左右镜像。
void display_flush_direct();
