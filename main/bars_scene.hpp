#pragma once

#include <stdint.h>

void bars_frame(float dt_sec, bool entered);
void bars_color(uint8_t* r, uint8_t* g, uint8_t* b);
void bars_apply(uint8_t r, uint8_t g, uint8_t b);
