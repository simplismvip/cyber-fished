#include "campfire_fx.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t g_max_alloc = (size_t)-1;
static int g_live = 0;
static int g_fails = 0;

static void *test_malloc(size_t n)
{
    if (n > g_max_alloc) {
        return NULL;
    }
    void *p = malloc(n);
    if (p) {
        ++g_live;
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

int main(void)
{
    cf_cfg_t cfg;
    uint16_t *fb = (uint16_t *)calloc(CF_W * CF_H, sizeof(uint16_t));
    if (!fb) {
        printf("FAIL framebuffer\n");
        return 1;
    }

    g_max_alloc = 8192;
    Expect(cf_acquire() == 1, "acquire succeeds when blocks above 8KB are refused");
    cf_default_cfg(&cfg);
    cf_step(1, &cfg);
    cf_render(1, &cfg, fb);
    Expect(g_live >= 4, "heat field is held in several small blocks");
    cf_release();
    Expect(g_live == 0, "release returns every block");

    g_max_alloc = 8192;
    Expect(cf_acquire() == 1, "acquire works again after release");
    cf_release();
    Expect(g_live == 0, "second release returns every block");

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
