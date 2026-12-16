#pragma once

#include <stdint.h>

void pendulum_frame(float dt_sec);
// links 为 2–4，force 为 0 轻、1 适中、2 用力。传 -1 表示这一项不改。
void pendulum_set(int links, int force);
void pendulum_trail_apply(uint8_t r, uint8_t g, uint8_t b);
void pendulum_status(int* links, int* force, uint8_t* r, uint8_t* g, uint8_t* b);
