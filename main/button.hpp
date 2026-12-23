#pragma once

#include <stdint.h>

enum class ButtonEvent : uint8_t { None, Short, Long };

void button_init();
ButtonEvent button_poll();
// 丢掉队列里积压的事件。配网扫描和试连会阻塞主循环几秒到十几秒，
// 这期间按下的键不该在阻塞结束后被当成「取消配网」执行。
void button_flush();
