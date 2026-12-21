#pragma once

#include <math.h>
#include <stdint.h>

// 32x32 像素团子。蜜桃身子、头顶两片叶子，按 5 倍缩小后确认。
constexpr int kMochiN = 32;
constexpr int kMochiScale = 5;
constexpr int kMochiOrigin = (240 - kMochiN * kMochiScale) / 2;

enum class MochiFace : uint8_t { Idle, Blink, Happy, Surprised, Sleep, Yawn, Curious, Shy };

inline void MochiSet(char grid[kMochiN][kMochiN + 1], int x, int y, char ch) {
    if (static_cast<unsigned>(x) < kMochiN && static_cast<unsigned>(y) < kMochiN) {
        grid[y][x] = ch;
    }
}

inline void MochiBody(char grid[kMochiN][kMochiN + 1], int oy) {
    constexpr float kCx = 15.5f;
    constexpr float kCy = 18.4f;
    constexpr float kRx = 13.5f;
    constexpr float kRy = 12.3f;
    for (int y = 0; y < kMochiN; ++y) {
        for (int x = 0; x < kMochiN; ++x) {
            const float dx = (static_cast<float>(x) + 0.5f - kCx) / kRx;
            const float dy = (static_cast<float>(y) + 0.5f - kCy - static_cast<float>(oy)) / kRy;
            const float d = dx * dx + dy * dy;
            if (d <= 1.0f) {
                MochiSet(grid, x, y, 'b');
            } else if (d <= 1.20f) {
                MochiSet(grid, x, y, 'o');
            }
        }
    }
    for (int x = 9; x < 23; ++x) {
        MochiSet(grid, x, 31, 's');
    }
    for (int x = 11; x < 21; ++x) {
        MochiSet(grid, x, 30, 's');
    }
}

inline void MochiLeaf(char grid[kMochiN][kMochiN + 1], float cx, float cy, float rx, float ry, float tilt) {
    const float co = cosf(tilt);
    const float si = sinf(tilt);
    bool inside[kMochiN][kMochiN] = {};
    for (int y = 0; y < kMochiN; ++y) {
        for (int x = 0; x < kMochiN; ++x) {
            const float lx = static_cast<float>(x) + 0.5f - cx;
            const float ly = static_cast<float>(y) + 0.5f - cy;
            const float u = lx * co + ly * si;
            const float v = -lx * si + ly * co;
            if ((u / rx) * (u / rx) + (v / ry) * (v / ry) <= 1.0f) {
                inside[y][x] = true;
                MochiSet(grid, x, y, 'l');
            }
        }
    }
    for (int y = 0; y < kMochiN; ++y) {
        for (int x = 0; x < kMochiN; ++x) {
            if (!inside[y][x]) {
                continue;
            }
            const int nx[4] = {x + 1, x - 1, x, x};
            const int ny[4] = {y, y, y + 1, y - 1};
            for (int i = 0; i < 4; ++i) {
                if (static_cast<unsigned>(nx[i]) >= kMochiN || static_cast<unsigned>(ny[i]) >= kMochiN ||
                    grid[ny[i]][nx[i]] == '.') {
                    MochiSet(grid, nx[i], ny[i], 'g');
                }
            }
        }
    }
}

inline void MochiLeaves(char grid[kMochiN][kMochiN + 1], int bob) {
    MochiSet(grid, 15, 6 + bob, 'g');
    MochiSet(grid, 16, 6 + bob, 'g');
    MochiSet(grid, 15, 7 + bob, 'g');
    MochiSet(grid, 16, 7 + bob, 'g');
    MochiLeaf(grid, 12.2f, 4.4f + static_cast<float>(bob), 3.4f, 1.8f, 0.55f);
    MochiLeaf(grid, 19.6f, 3.8f + static_cast<float>(bob), 3.4f, 1.8f, -0.55f);
}

inline void MochiBlush(char grid[kMochiN][kMochiN + 1], int oy, bool big) {
    const int spots[][2] = {{8, 20},  {9, 20},  {10, 20}, {8, 21},  {9, 21},  {10, 21},
                            {21, 20}, {22, 20}, {23, 20}, {21, 21}, {22, 21}, {23, 21}};
    for (const auto& spot : spots) {
        if (grid[spot[1] + oy][spot[0]] == 'b') {
            MochiSet(grid, spot[0], spot[1] + oy, 'p');
        }
    }
    if (big) {
        const int wide[][2] = {{7, 20}, {11, 20}, {7, 21}, {11, 21}, {20, 20}, {24, 20}, {20, 21}, {24, 21}};
        for (const auto& spot : wide) {
            if (static_cast<unsigned>(spot[1] + oy) < kMochiN && grid[spot[1] + oy][spot[0]] == 'b') {
                MochiSet(grid, spot[0], spot[1] + oy, 'p');
            }
        }
    }
    MochiSet(grid, 9, 20 + oy, 'h');
    MochiSet(grid, 22, 20 + oy, 'h');
}

inline void MochiWMouth(char grid[kMochiN][kMochiN + 1], int oy) {
    MochiSet(grid, 13, 22 + oy, 'k');
    MochiSet(grid, 15, 22 + oy, 'k');
    MochiSet(grid, 17, 22 + oy, 'k');
    MochiSet(grid, 14, 23 + oy, 'k');
    MochiSet(grid, 16, 23 + oy, 'k');
}

inline void MochiOpenEyes(char grid[kMochiN][kMochiN + 1], int oy, int gaze, int eye_y) {
    const int eyes[2] = {10 + gaze, 20 + gaze};
    for (int i = 0; i < 2; ++i) {
        const int ex = eyes[i];
        MochiSet(grid, ex, eye_y + oy, 'k');
        MochiSet(grid, ex + 1, eye_y + oy, 'k');
        MochiSet(grid, ex - 1, eye_y + 1 + oy, 'k');
        MochiSet(grid, ex, eye_y + 1 + oy, 'h');
        MochiSet(grid, ex + 1, eye_y + 1 + oy, 'k');
        MochiSet(grid, ex + 2, eye_y + 1 + oy, 'k');
        MochiSet(grid, ex - 1, eye_y + 2 + oy, 'k');
        MochiSet(grid, ex, eye_y + 2 + oy, 'k');
        MochiSet(grid, ex + 1, eye_y + 2 + oy, 'k');
        MochiSet(grid, ex + 2, eye_y + 2 + oy, 'k');
        MochiSet(grid, ex, eye_y + 3 + oy, 'k');
        MochiSet(grid, ex + 1, eye_y + 3 + oy, 'k');
    }
}

inline void MochiFaceDraw(char grid[kMochiN][kMochiN + 1], MochiFace face, int oy) {
    if (face == MochiFace::Happy) {
        const int eyes[2] = {8, 19};
        for (int i = 0; i < 2; ++i) {
            const int ex = eyes[i];
            MochiSet(grid, ex + 1, 15 + oy, 'k');
            MochiSet(grid, ex + 2, 15 + oy, 'k');
            MochiSet(grid, ex, 16 + oy, 'k');
            MochiSet(grid, ex + 3, 16 + oy, 'k');
        }
        MochiWMouth(grid, oy);
    } else if (face == MochiFace::Blink) {
        const int eyes[2] = {10, 20};
        for (int i = 0; i < 2; ++i) {
            const int ex = eyes[i];
            for (int dx = -1; dx <= 2; ++dx) {
                MochiSet(grid, ex + dx, 17 + oy, 'k');
            }
        }
        MochiWMouth(grid, oy);
    } else if (face == MochiFace::Sleep) {
        const int eyes[2] = {9, 19};
        for (int i = 0; i < 2; ++i) {
            const int ex = eyes[i];
            for (int dx = 0; dx < 4; ++dx) {
                MochiSet(grid, ex + dx, 16 + oy, 'k');
            }
        }
        MochiSet(grid, 14, 22 + oy, 'k');
        MochiSet(grid, 15, 22 + oy, 'k');
        MochiSet(grid, 16, 22 + oy, 'k');
    } else if (face == MochiFace::Surprised) {
        const int eyes[2] = {9, 19};
        for (int i = 0; i < 2; ++i) {
            const int ex = eyes[i];
            MochiSet(grid, ex + 1, 14 + oy, 'k');
            MochiSet(grid, ex + 2, 14 + oy, 'k');
            MochiSet(grid, ex, 15 + oy, 'k');
            MochiSet(grid, ex + 1, 15 + oy, 'h');
            MochiSet(grid, ex + 2, 15 + oy, 'k');
            MochiSet(grid, ex + 3, 15 + oy, 'k');
            for (int yy = 16; yy <= 17; ++yy) {
                for (int dx = 0; dx < 4; ++dx) {
                    MochiSet(grid, ex + dx, yy + oy, 'k');
                }
            }
            MochiSet(grid, ex + 1, 18 + oy, 'k');
            MochiSet(grid, ex + 2, 18 + oy, 'k');
        }
        MochiSet(grid, 15, 21 + oy, 'k');
        MochiSet(grid, 16, 21 + oy, 'k');
        MochiSet(grid, 14, 22 + oy, 'k');
        MochiSet(grid, 17, 22 + oy, 'k');
        MochiSet(grid, 14, 23 + oy, 'k');
        MochiSet(grid, 17, 23 + oy, 'k');
        MochiSet(grid, 15, 24 + oy, 'k');
        MochiSet(grid, 16, 24 + oy, 'k');
    } else if (face == MochiFace::Yawn) {
        const int eyes[2] = {9, 19};
        for (int i = 0; i < 2; ++i) {
            const int ex = eyes[i];
            for (int dx = 0; dx < 4; ++dx) {
                MochiSet(grid, ex + dx, 16 + oy, 'k');
            }
        }
        const int mouth[][2] = {{14, 21}, {15, 21}, {16, 21}, {17, 21}, {13, 22}, {18, 22}, {13, 23},
                                {18, 23}, {13, 24}, {18, 24}, {14, 25}, {15, 25}, {16, 25}, {17, 25}};
        for (const auto& cell : mouth) {
            MochiSet(grid, cell[0], cell[1] + oy, 'k');
        }
    } else if (face == MochiFace::Curious) {
        MochiOpenEyes(grid, oy, 0, 13);
        MochiSet(grid, 15, 22 + oy, 'k');
        MochiSet(grid, 16, 22 + oy, 'k');
        MochiSet(grid, 14, 23 + oy, 'k');
        MochiSet(grid, 17, 23 + oy, 'k');
        MochiSet(grid, 15, 24 + oy, 'k');
        MochiSet(grid, 16, 24 + oy, 'k');
    } else if (face == MochiFace::Shy) {
        MochiOpenEyes(grid, oy, -2, 15);
        MochiWMouth(grid, oy);
    } else {
        MochiOpenEyes(grid, oy, 0, 15);
        MochiWMouth(grid, oy);
    }
}

inline void MochiZzz(char grid[kMochiN][kMochiN + 1]) {
    const int marks[][2] = {{26, 7}, {27, 7}, {28, 7}, {28, 8}, {27, 9}, {26, 10}, {27, 10}, {28, 10},
                            {29, 3}, {30, 3}, {31, 3}, {31, 4}, {30, 5}, {29, 6}, {30, 6}, {31, 6}};
    for (const auto& cell : marks) {
        if (grid[cell[1]][cell[0]] == '.') {
            MochiSet(grid, cell[0], cell[1], 'z');
        }
    }
}

inline void mochi_pixel_compose(char grid[kMochiN][kMochiN + 1], MochiFace face, int oy, int leaf_bob) {
    for (int y = 0; y < kMochiN; ++y) {
        for (int x = 0; x < kMochiN; ++x) {
            grid[y][x] = '.';
        }
        grid[y][kMochiN] = '\0';
    }
    MochiBody(grid, oy);
    MochiLeaves(grid, leaf_bob);
    MochiBlush(grid, oy, face == MochiFace::Shy);
    MochiFaceDraw(grid, face, oy);
    if (face == MochiFace::Sleep) {
        MochiZzz(grid);
    }
}
