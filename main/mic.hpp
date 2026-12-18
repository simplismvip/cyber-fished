#pragma once

#include <stdint.h>

// 进入律动条时调用。没焊 INMP441 会在大约 200ms 后停在合成鼓点。
void mic_on_enter();
void mic_release();
void mic_poll(float dt_sec);
bool mic_live();
// 最近一段声音，-127..127。只有 mic_live() 时有效。
void mic_wave(int16_t* dst, int n);
// 低音包络 0..255。只有 mic_live() 时有效。
int mic_beat();
// 和 baby_cry 同一套：去掉直流后的 dBFS 再加 108，限制在 0..120。
// 麦克风正在采集时才更新。
bool mic_noise_ready();
float mic_noise_db();
