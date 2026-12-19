#pragma once

void tank_init();
void tank_frame(float dt_sec, bool fresh_background);
void tank_feed();
// 手机在另一个任务里调用，下一帧鱼缸再真正撒饲料。
void tank_request_feed();
void tank_request_air();
void tank_request_add();
void tank_request_cast();
void tank_request_reel();
int tank_food_count();
int tank_fish_count();
int tank_fish_max();
const char* tank_play_name();
const char* tank_bite_name();
