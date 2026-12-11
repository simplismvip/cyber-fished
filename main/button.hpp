#pragma once

#include <stdint.h>

enum class ButtonEvent : uint8_t { None, Short, Long };

void button_init();
ButtonEvent button_poll();
