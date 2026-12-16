#pragma once

#include <stdint.h>

void flame_frame(float dt_sec);
void flame_release();
void flame_color(uint8_t* r, uint8_t* g, uint8_t* b);
void flame_apply(uint8_t r, uint8_t g, uint8_t b);
