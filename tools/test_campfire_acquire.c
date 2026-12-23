#include "campfire_fx.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t g_max_alloc = (size_t)-1;
static size_t g_budget = (size_t)-1;
static size_t g_live_bytes = 0;
static int g_live = 0;
static int g_fails = 0;

static void *test_malloc(size_t n)
{
    if (n > g_max_alloc || g_live_bytes + n > g_budget) {
        return NULL;
    }
    void *p = malloc(n);
    if (p) {
        ++g_live;
        g_live_bytes += n;
    }
    return p;
}

static void test_free(void *p)
{
    if (p) {
        --g_live;
        free(p);
    }
}

#define malloc test_malloc
#define free test_free
#include "campfire_fx.c"
#undef malloc
#undef free

static void Expect(int ok, const char *name)
{
    if (!ok) {
        printf("FAIL %s\n", name);
        ++g_fails;
    }
}

static int Bright(uint16_t c)
{
    const int r = (c >> 11) & 31;
    const int g = (c >> 5) & 63;
    return r >= 18 && g >= 24;
}

static int FireSpan(const uint16_t *fb)
{
    int min_x = CF_W;
    int max_x = -1;
    for (int y = 140; y < 210; y++) {
        for (int x = 0; x < CF_W; x++) {
            if (!Bright(fb[y * CF_W + x])) {
                continue;
            }
            if (x < min_x) {
                min_x = x;
            }
            if (x > max_x) {
                max_x = x;
            }
        }
    }
    return max_x >= min_x ? (max_x - min_x + 1) : 0;
}

int main(void)
{
    cf_cfg_t cfg;
    uint16_t *fb = (uint16_t *)calloc(CF_W * CF_H, sizeof(uint16_t));
    if (!fb) {
        printf("FAIL framebuffer\n");
        return 1;
    }

    g_max_alloc = 8192;
    g_budget = (size_t)-1;
    Expect(cf_acquire() == 1, "acquire succeeds when blocks above 8KB are refused");
    Expect(g_live_bytes <= 8192, "heat field and sparks stay within 8KB");
    cf_default_cfg(&cfg);
    for (uint32_t t = 1; t <= 24; t++) {
        cf_step(t, &cfg);
    }
    cf_render(24, &cfg, fb);
    Expect(FireSpan(fb) >= 60, "fire still covers a wide band on the screen");
    Expect(g_live >= 4, "heat field is held in several small blocks");
    cf_release();
    g_live_bytes = 0;
    Expect(g_live == 0, "release returns every block");

    g_max_alloc = 8192;
    g_budget = 12288;
    Expect(cf_acquire() == 1, "acquire succeeds when only 12KB heap remains");
    cf_release();
    g_live_bytes = 0;
    Expect(g_live == 0, "second release returns every block");

    g_budget = (size_t)-1;
    g_max_alloc = 64;
    Expect(cf_acquire() == 0, "acquire fails when even a small block is refused");
    Expect(g_live == 0, "failed acquire leaves no block behind");

    free(fb);
    if (g_fails) {
        printf("%d failed\n", g_fails);
        return 1;
    }
    printf("ok\n");
    return 0;
}
