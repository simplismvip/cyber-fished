#include "mochi_pixel.hpp"

#include <stdio.h>

static int g_fails = 0;

static void Expect(bool ok, const char* name) {
    if (!ok) {
        printf("FAIL %s\n", name);
        ++g_fails;
    }
}

static char At(const char grid[kMochiN][kMochiN + 1], int x, int y) {
    if (static_cast<unsigned>(x) >= kMochiN || static_cast<unsigned>(y) >= kMochiN) {
        return '?';
    }
    return grid[y][x];
}

int main() {
    char grid[kMochiN][kMochiN + 1];

    Expect(kMochiN == 32, "pixel mochi uses the approved 32 grid");
    Expect(kMochiScale == 5, "pixel mochi uses the smaller preview scale");
    Expect(kMochiOrigin == 40, "smaller mochi stays centered on the 240 screen");
    Expect(kMochiN * kMochiScale == 160, "smaller mochi is 160 pixels wide");

    mochi_pixel_compose(grid, MochiFace::Idle, 0, 0);
    Expect(At(grid, 15, 18) == 'b', "idle body keeps the peach fill");
    Expect(At(grid, 1, 18) == 'o' && At(grid, 29, 18) == 'o', "idle body keeps the brown outline");
    Expect(At(grid, 12, 4) == 'l' && At(grid, 19, 3) == 'l', "idle keeps the two top leaves");
    Expect(At(grid, 10, 15) == 'k' && At(grid, 20, 15) == 'k', "idle eyes are open");
    Expect(At(grid, 10, 16) == 'h', "idle left eye keeps the highlight");
    Expect(At(grid, 13, 22) == 'k' && At(grid, 15, 22) == 'k' && At(grid, 17, 22) == 'k',
           "idle mouth keeps the W peaks");
    Expect(At(grid, 14, 23) == 'k' && At(grid, 16, 23) == 'k', "idle mouth keeps the W dips");
    Expect(At(grid, 9, 20) == 'h' && At(grid, 8, 21) == 'p', "idle keeps the blush");
    Expect(At(grid, 0, 20) == '.', "idle has no octopus tentacles");

    mochi_pixel_compose(grid, MochiFace::Happy, -1, 0);
    Expect(At(grid, 9, 14) == 'k' && At(grid, 8, 15) == 'k' && At(grid, 11, 15) == 'k',
           "happy eyes lift with the hop");
    Expect(At(grid, 10, 14) != 'h', "happy eyes are closed smile arcs");

    mochi_pixel_compose(grid, MochiFace::Sleep, 0, 0);
    Expect(At(grid, 9, 16) == 'k' && At(grid, 12, 16) == 'k', "sleep eyes are horizontal");
    Expect(At(grid, 10, 15) == 'b', "sleep does not keep the idle eye");
    Expect(At(grid, 15, 22) == 'k', "sleep keeps the small mouth");
    Expect(At(grid, 27, 7) == 'z' && At(grid, 30, 3) == 'z', "sleep keeps the z marks");

    mochi_pixel_compose(grid, MochiFace::Surprised, -1, 0);
    Expect(At(grid, 10, 13) == 'k' && At(grid, 9, 16) == 'k', "surprised eyes are tall");
    Expect(At(grid, 15, 20) == 'k' && At(grid, 14, 21) == 'k' && At(grid, 15, 23) == 'k',
           "surprised mouth is an open ring");

    mochi_pixel_compose(grid, MochiFace::Yawn, 0, 0);
    Expect(At(grid, 9, 16) == 'k' && At(grid, 12, 16) == 'k', "yawn eyes stay shut");
    Expect(At(grid, 13, 22) == 'k' && At(grid, 18, 22) == 'k' && At(grid, 15, 25) == 'k',
           "yawn mouth is a tall open box");

    mochi_pixel_compose(grid, MochiFace::Curious, 0, 0);
    Expect(At(grid, 10, 13) == 'k' && At(grid, 10, 16) == 'k', "curious eyes look upward");
    Expect(At(grid, 15, 22) == 'k' && At(grid, 14, 23) == 'k', "curious mouth is a small ring");

    mochi_pixel_compose(grid, MochiFace::Shy, 0, 0);
    Expect(At(grid, 8, 15) == 'k' && At(grid, 18, 15) == 'k', "shy eyes look aside");
    Expect(At(grid, 7, 20) == 'p' && At(grid, 24, 20) == 'p', "shy blush is wider");

    mochi_pixel_compose(grid, MochiFace::Idle, 0, -1);
    Expect(At(grid, 12, 3) == 'l', "sprout bob lifts the leaves");

    if (g_fails == 0) {
        printf("ok\n");
        return 0;
    }
    printf("%d failed\n", g_fails);
    return 1;
}
