#include "mochi_tint.hpp"

#include <stdio.h>

static int g_fails = 0;

static void Expect(bool ok, const char* name) {
    if (!ok) {
        printf("FAIL %s\n", name);
        ++g_fails;
    }
}

static bool Near(uint8_t got, int want, int slack) {
    const int d = static_cast<int>(got) - want;
    return d >= -slack && d <= slack;
}

int main() {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;

    MochiOutline(247, 196, 193, &r, &g, &b);
    Expect(Near(r, 134, 4) && Near(g, 108, 4) && Near(b, 101, 4), "peach outline stays a darker peach");
    Expect(r < 247 && g < 196 && b < 193, "peach outline is darker than the fill");

    MochiBlush(247, 196, 193, &r, &g, &b);
    Expect(Near(r, 232, 6) && Near(g, 140, 6) && Near(b, 138, 6), "peach blush stays a deeper pink");

    MochiOutline(198, 230, 214, &r, &g, &b);
    Expect(g > r && g > b, "mint outline stays green");
    Expect(r < 198 && g < 230 && b < 214, "mint outline is darker than the fill");

    MochiOutline(20, 20, 20, &r, &g, &b);
    Expect(r > 20 && g > 20 && b > 20, "a dark fill gets a lighter outline");

    if (g_fails == 0) {
        printf("ok\n");
        return 0;
    }
    printf("%d failed\n", g_fails);
    return 1;
}
