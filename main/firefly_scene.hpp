#pragma once

#include <stddef.h>
#include <stdint.h>

void firefly_frame(float dt_sec);
// 配置页按小块送来像素动图。先擦分区，再按偏移写入，收齐后补上头。
bool firefly_store_begin(int frames, int delay);
bool firefly_store_write(size_t offset, const uint8_t* data, size_t len);
bool firefly_store_finish();
void firefly_store_abort();
