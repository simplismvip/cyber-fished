#pragma once

#include <stdint.h>

// 连上家里的 Wi-Fi 之后，在板子自己的地址上提供一个很小的页面。
// 配网热点占用 80 端口时会先停掉它。
void pet_http_poll();
void pet_http_stop();
void desk_note_scene(uint8_t scene);
