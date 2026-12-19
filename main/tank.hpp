#pragma once

void tank_init();
void tank_frame(float dt_sec, bool fresh_background);
void tank_feed();
// 手机在另一个任务里调用，下一帧鱼缸再真正撒饲料。
void tank_request_feed();
void tank_request_air();
int tank_food_count();
