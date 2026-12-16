#pragma once

#include <stdint.h>

void flower_frame(float dt_sec);

// mode 0 按月份和轮换，1 固定。season：0 春、1 夏、2 秋、3 冬。
// sky：晴、多云、大风，然后春夏秋是下雨/打雷，冬天是下雪。
void flower_apply(int mode, int season, int sky);
void flower_status(int* mode, int* season, int* sky);
void flower_ink_apply(uint8_t r, uint8_t g, uint8_t b);
void flower_ink(uint8_t* r, uint8_t* g, uint8_t* b);
