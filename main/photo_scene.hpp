#pragma once

#include <stddef.h>
#include <stdint.h>

void photo_frame(float dt_sec);
void photo_on_enter();
void photo_release();
// 配置页按小块送来 120×120 像素。先擦分区，再按偏移写入，收齐后补上头。
bool photo_store_begin();
bool photo_store_write(size_t offset, const uint8_t* data, size_t len);
bool photo_store_finish();
void photo_store_abort();
