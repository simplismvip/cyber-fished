#pragma once

#include <stdint.h>

void shift_frame();
void shift_status(uint8_t* days, char* on, int on_len, char* off, int off_len);
bool shift_apply(uint8_t days, const char* on, const char* off);
