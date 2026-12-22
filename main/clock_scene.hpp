#pragma once

#include <stdint.h>

void clock_frame(float dt_sec, bool entered);
void clock_status(uint8_t* theme, uint8_t* amp, uint8_t* gain);
void clock_apply(uint8_t theme, uint8_t amp, uint8_t gain);
