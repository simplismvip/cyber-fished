#pragma once

#include <stdint.h>

void photo_frame(float dt_sec);
void photo_on_enter();
void photo_release();
bool photo_waiting();
void photo_begin_wait();
void photo_cancel();
