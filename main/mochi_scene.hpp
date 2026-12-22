#pragma once

#include <stdint.h>

void mochi_frame(float dt_sec, bool entered);

// 心情、作息和手机互动。画面不在团子上时也要走，这样页面看到的是同一只宠物。
void mochi_live(float dt_sec, bool visible, bool entered);

// 预留给以后的按键（点按、长按、连点）。现在短按仍是切换场景。
// 传感器正占着表情时，这次请求会等该表情结束。
void mochi_next();

// 手机页面在另一任务里调用，只记下事件，画面仍由 mochi_live 决定。
enum class MochiPet : uint8_t { Here, Wake, Poke, Hello, Night };
void mochi_pet(MochiPet kind);

struct MochiStatus {
    char line[96];
    uint8_t energy;
    uint8_t bond;
    uint8_t social;
    uint8_t company;
    uint8_t asleep;
};
void mochi_status(MochiStatus* out);

// 脸的颜色。边框和腮红按这个颜色推出来，不单独给用户选。
void mochi_skin(uint8_t* r, uint8_t* g, uint8_t* b);
void mochi_skin_apply(uint8_t r, uint8_t g, uint8_t b);
