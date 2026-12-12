#pragma once

#include <stdint.h>

void photo_frame(float dt_sec);
bool photo_waiting();
void photo_begin_wait();
void photo_cancel();
