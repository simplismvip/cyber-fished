#pragma once

#include <stdint.h>

struct CountShown {
    char words[17];
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t from_n = 10;
    uint8_t to_n = 1;
};

void count_year_frame(float dt_sec, bool entered);
void count_birth_frame(float dt_sec, bool entered);
void count_release();
void count_status(CountShown* out);
bool count_apply(const char* words, uint8_t r, uint8_t g, uint8_t b, uint8_t from_n, uint8_t to_n);
