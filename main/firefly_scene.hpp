#pragma once

#include <cstdint>

void firefly_frame(float dt_sec);
// 网页传来的像素动图。blob 为 4 字节头（帧数、间隔）加像素，函数负责释放。
bool firefly_commit_upload(uint8_t* blob, int len);
