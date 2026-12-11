#pragma once

#include <stdint.h>

enum SpriteId {
    kSpClown = 0,
    kSpClownS,
    kSpBlue,
    kSpBlueS,
    kSpYellow,
    kSpYellowS,
    kSpTetra,
    kSpTetraS,
    kSpShark,
    kSpPlantA,
    kSpPlantB,
    kSpBubble,
    kSpPellet,
    kSpJelly0,
    kSpTree = kSpJelly0 + 8,
    kSpCount
};

struct Sprite {
    const uint16_t* rgb = nullptr;
    const uint8_t* alpha = nullptr;
    int w = 0;
    int h = 0;
};

void assets_init();
const Sprite* assets_sprite(int id);

int font_measure(const char* utf8, int size);
void font_draw(int x, int y, const char* utf8, int size, uint16_t color);
