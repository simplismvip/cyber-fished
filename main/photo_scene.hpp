#pragma once

#include <stddef.h>
#include <stdint.h>

void photo_frame(float dt_sec);
void photo_on_enter();
void photo_release();
bool photo_waiting();
void photo_begin_wait();
void photo_cancel();
// blob 共 12+28800 字节，像素从第 12 字节开始。补上头后写入闪存。
// 擦写在单独任务里做。返回前一定会 free(blob)。正在走服务器传图时会拒绝。
bool photo_commit_upload(uint8_t* blob);
