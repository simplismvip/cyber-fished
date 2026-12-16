#pragma once

#include <stdint.h>

void mochi_frame(float dt_sec, bool entered);

// 预留给以后的按键（点按、长按、连点）。现在短按仍是切换场景。
// 传感器正占着表情时，这次请求会等该表情结束。
void mochi_next();
