/*
 * campfire_fx.c — 篝火渲染器 / ESP32-C3
 *
 * 算法（和网页 CORE 段同一份整数运算）：
 *   1) 火源：底部一行  h = 255*(1-|dx|/W) * wave(x,t)
 *      wave 是两条不同频率正弦叠加 → 横向 3~5 个热点、随时间漂移 → 几条独立火舌。
 *   2) 上升：自下而上原地更新  h = field[y+1][x+jit+shear] - (cool + rand + dx^2*lat)
 *      - jit   ±1 随机抖动，把整齐的锥打散成飘动的舌
 *      - shear 每行累积横移 = 风
 *      - dx^2*lat 侧向冷却，边缘冷得快 → 火焰收成上窄下宽的锥
 *   3) 合成：夜空+星 → 径向暖光(抖动去色带) → 火焰查色带 → 交叉木柴 → 火星
 *
 * 调色板分区：0-15 夜空 / 16-31 暖光 / 32-47 木柴 / 48-55 星 / 56-255 火焰
 *
 * 热场 26KB 只在火苗场景里申请。颜色直接写进已有的 RGB565 帧缓冲，不再另留整屏索引。
 */
#include <stdlib.h>
#include <string.h>

#include "campfire_fx.h"

/* ------------------------------------------------------------ 几何常量 */
#define SCR      CF_W
#define FW       160                 /* 火场宽 */
#define FH       164                 /* 火场高 */
#define FSX      40                  /* 火场左上角屏幕坐标 */
#define FSY      76
#define LW       124                 /* 木柴窗口 */
#define LH       38
#define LX       58
#define LY       202
#define TH       8                   /* 热值低于此不绘制 = 火焰最外层的暗红边界 */
#define SPK_MAX  40
#define RND_N    1024
#define GLO_N    1024                /* 暖光查表：d2>>6 */
#define GLO_S    6

/* ------------------------------------------------------------ 状态 */
static uint8_t *s_field;
static uint8_t *s_mask;
static uint8_t *s_rnd;
static uint8_t *s_glow;
static int16_t *s_wind;
static uint16_t *s_pal;
static uint32_t s_seed = 1;

typedef struct {
    int32_t x, y;      /* Q8 屏幕坐标 */
    int32_t vx, vy;    /* Q8 每帧速度 */
    int16_t a, l;      /* 年龄 / 寿命 */
} spark_t;

static spark_t *s_spark;

/* Q12 正弦表：round(sin(2*pi*i/256)*4096)，init 时算会调 libm，这里直接常量 */
static const int16_t S_SIN[256] = {
    0, 101, 201, 301, 401, 501, 601, 700, 799, 897, 995, 1092,
    1189, 1285, 1380, 1474, 1567, 1660, 1751, 1842, 1931, 2019, 2106, 2191,
    2276, 2359, 2440, 2520, 2598, 2675, 2751, 2824, 2896, 2967, 3035, 3102,
    3166, 3229, 3290, 3349, 3406, 3461, 3513, 3564, 3612, 3659, 3703, 3745,
    3784, 3822, 3857, 3889, 3920, 3948, 3973, 3996, 4017, 4036, 4052, 4065,
    4076, 4085, 4091, 4095, 4096, 4095, 4091, 4085, 4076, 4065, 4052, 4036,
    4017, 3996, 3973, 3948, 3920, 3889, 3857, 3822, 3784, 3745, 3703, 3659,
    3612, 3564, 3513, 3461, 3406, 3349, 3290, 3229, 3166, 3102, 3035, 2967,
    2896, 2824, 2751, 2675, 2598, 2520, 2440, 2359, 2276, 2191, 2106, 2019,
    1931, 1842, 1751, 1660, 1567, 1474, 1380, 1285, 1189, 1092, 995, 897,
    799, 700, 601, 501, 401, 301, 201, 101, 0, -101, -201, -301,
    -401, -501, -601, -700, -799, -897, -995, -1092, -1189, -1285, -1380, -1474,
    -1567, -1660, -1751, -1842, -1931, -2019, -2106, -2191, -2276, -2359, -2440, -2520,
    -2598, -2675, -2751, -2824, -2896, -2967, -3035, -3102, -3166, -3229, -3290, -3349,
    -3406, -3461, -3513, -3564, -3612, -3659, -3703, -3745, -3784, -3822, -3857, -3889,
    -3920, -3948, -3973, -3996, -4017, -4036, -4052, -4065, -4076, -4085, -4091, -4095,
    -4096, -4095, -4091, -4085, -4076, -4065, -4052, -4036, -4017, -3996, -3973, -3948,
    -3920, -3889, -3857, -3822, -3784, -3745, -3703, -3659, -3612, -3564, -3513, -3461,
    -3406, -3349, -3290, -3229, -3166, -3102, -3035, -2967, -2896, -2824, -2751, -2675,
    -2598, -2520, -2440, -2359, -2276, -2191, -2106, -2019, -1931, -1842, -1751, -1660,
    -1567, -1474, -1380, -1285, -1189, -1092, -995, -897, -799, -700, -601, -501,
    -401, -301, -201, -101
};

/* ------------------------------------------------------------ 小工具 */
/* 线性插值，t 0..256，和网页的 lerp() 完全一致（含负数算术右移） */
static inline int lerp1(int a, int b, int t) { return a + (((b - a) * t) >> 8); }

static inline uint16_t rgb565(int r, int g, int b)
{
    if (r < 0) r = 0; else if (r > 255) r = 255;
    if (g < 0) g = 0; else if (g > 255) g = 255;
    if (b < 0) b = 0; else if (b > 255) b = 255;
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

/* 查表正弦：参数是 Q16 相位（低 16 位有效），返回 Q12 */
static inline int32_t cf_sin(uint32_t p16)
{
    const uint32_t p = p16 & 0xFFFFu;
    const uint32_t i = p >> 8;
    const int32_t a = S_SIN[i], b = S_SIN[(i + 1) & 255];
    return a + (((b - a) * (int32_t)(p & 255)) >> 8);
}

static inline uint8_t cf_rand(uint32_t i) { return s_rnd[i & (RND_N - 1)]; }

/* 下一个随机数（稀疏火星用），返回 0..0x7FFFFF */
static inline uint32_t cf_rndn(void)
{
    s_seed = (uint32_t)(s_seed * 1103515245u + 12345u) & 0x7FFFFFFFu;
    return s_seed >> 8;
}

/* ------------------------------------------------------------ 调色板 */
typedef struct { uint8_t p, r, g, b; } stop_t;

static const stop_t G0[] = { {16, 5, 3, 4}, {32, 138, 19, 32} };      /* 篝火 */
static const stop_t G1[] = { {16, 3, 5, 4}, {32, 26, 150, 58} };      /* 鬼火 */
static const stop_t G2[] = { {16, 4, 5, 8}, {32, 40, 92, 190} };      /* 冰焰 */
static const stop_t G3[] = { {16, 5, 2, 2}, {32, 150, 52, 20} };      /* 熔岩 */

static const stop_t F0[] = {                                          /* 篝火 */
    {56, 4, 2, 3},    {66, 70, 8, 3},     {80, 150, 24, 4},  {102, 215, 52, 6},
    {124, 250, 100, 16}, {150, 255, 152, 34}, {176, 255, 192, 74}, {200, 255, 214, 112},
    {232, 255, 236, 168}, {247, 255, 250, 225}, {255, 255, 255, 255} };

static const stop_t F1[] = {                                          /* 鬼火 */
    {56, 2, 4, 3},    {68, 6, 44, 16},   {86, 14, 96, 34},  {108, 26, 160, 60},
    {130, 60, 208, 96}, {155, 120, 236, 140}, {180, 180, 250, 190}, {210, 220, 255, 225},
    {240, 240, 255, 242}, {255, 255, 255, 255} };

static const stop_t F2[] = {                                          /* 冰焰 */
    {56, 3, 3, 6},    {68, 8, 20, 60},   {86, 18, 56, 130}, {108, 30, 110, 200},
    {130, 60, 170, 240}, {155, 120, 210, 252}, {180, 180, 235, 255}, {210, 220, 248, 255},
    {240, 240, 252, 255}, {255, 255, 255, 255} };

static const stop_t F3[] = {                                          /* 熔岩 */
    {56, 3, 1, 1},    {68, 60, 6, 2},    {84, 130, 18, 3}, {104, 190, 40, 4},
    {124, 228, 76, 8}, {150, 248, 120, 18}, {176, 255, 166, 46}, {200, 255, 200, 92},
    {230, 255, 228, 150}, {250, 255, 248, 215}, {255, 255, 255, 255} };

static const stop_t LOGS[] = {
    {32, 5, 4, 4}, {36, 26, 15, 11}, {40, 58, 30, 18}, {44, 120, 58, 30}, {47, 220, 120, 58} };

#define NSTOP(a) ((int)(sizeof(a) / sizeof(a[0])))

static void ramp(const stop_t *s, int n)
{
    for (int k = 0; k < n - 1; k++) {
        const int p0 = s[k].p, p1 = s[k + 1].p;
        const int d = (p1 - p0) ? (p1 - p0) : 1;
        for (int i = p0; i <= p1; i++) {
            const int t = ((i - p0) * 256) / d;
            s_pal[i] = rgb565(lerp1(s[k].r, s[k + 1].r, t),
                              lerp1(s[k].g, s[k + 1].g, t),
                              lerp1(s[k].b, s[k + 1].b, t));
        }
    }
}

void cf_set_palette(uint8_t theme)
{
    switch (theme & 3) {
    case 1:  ramp(G1, NSTOP(G1)); ramp(F1, NSTOP(F1)); break;
    case 2:  ramp(G2, NSTOP(G2)); ramp(F2, NSTOP(F2)); break;
    case 3:  ramp(G3, NSTOP(G3)); ramp(F3, NSTOP(F3)); break;
    default: ramp(G0, NSTOP(G0)); ramp(F0, NSTOP(F0)); break;
    }

    /* 0-15 夜空：深蓝渐变 */
    for (int i = 0; i < 16; i++) {
        const int t = i * 16;
        s_pal[i] = rgb565(lerp1(8, 22, t), lerp1(3, 9, t), lerp1(2, 6, t));
    }
    ramp(LOGS, NSTOP(LOGS));
    /* 48-55 星 */
    for (int i = 48; i <= 55; i++) {
        const int t = (i - 48) * 36;
        s_pal[i] = rgb565(lerp1(62, 245, t), lerp1(44, 232, t), lerp1(40, 225, t));
    }
}

/* ------------------------------------------------------------ 木柴烘焙 */
/* 3 根交叉圆柱，存成 id*64+shade 的窗口掩码；相邻不同 id 的像素标 255 = 缝隙 */
static void bake_logs(void)
{
    static const struct { int ax, ay, bx, by, r; } L[3] = {
        { 16, 32, 108, 16, 8 },
        { 20, 14, 112, 34, 8 },
        { 10, 36, 116, 37, 7 }
    };

    memset(s_mask, 0, LW * LH);

    for (int li = 0; li < 3; li++) {
        const int dx = L[li].bx - L[li].ax, dy = L[li].by - L[li].ay;
        const int len2 = dx * dx + dy * dy, r2 = L[li].r * L[li].r;
        int x0 = L[li].ax < L[li].bx ? L[li].ax : L[li].bx;
        int x1 = L[li].ax < L[li].bx ? L[li].bx : L[li].ax;
        int y0 = L[li].ay < L[li].by ? L[li].ay : L[li].by;
        int y1 = L[li].ay < L[li].by ? L[li].by : L[li].ay;
        x0 -= L[li].r + 1; if (x0 < 0) x0 = 0;
        y0 -= L[li].r + 1; if (y0 < 0) y0 = 0;
        x1 += L[li].r + 1; if (x1 > LW - 1) x1 = LW - 1;
        y1 += L[li].r + 1; if (y1 > LH - 1) y1 = LH - 1;

        for (int y = y0; y <= y1; y++) {
            for (int x = x0; x <= x1; x++) {
                const int px = x - L[li].ax, py = y - L[li].ay;
                int t = (int)(((int32_t)(px * dx + py * dy) * 65536) / len2);
                if (t < 0) t = 0; else if (t > 65536) t = 65536;
                const int nx = L[li].ax + ((dx * t) >> 16);
                const int ny = L[li].ay + ((dy * t) >> 16);
                const int dd = (x - nx) * (x - nx) + (y - ny) * (y - ny);
                if (dd > r2) continue;
                const int rt = (dd * 256) / r2;
                int shade = 60 - ((rt * 52) >> 8);
                if (shade < 0) shade = 0;
                const int o = y * LW + x;
                const int cur_id = s_mask[o] >> 6;
                if (cur_id != 0 && cur_id != li + 1) continue;
                s_mask[o] = (uint8_t)(((li + 1) << 6) | shade);
            }
        }
    }

    /* 缝隙 */
    for (int y = 0; y < LH; y++) {
        for (int x = 0; x < LW; x++) {
            const int o = y * LW + x, id = s_mask[o] >> 6;
            if (!id) continue;
            int gap = 0;
            if (x > 0      && (s_mask[o - 1]  >> 6) && (s_mask[o - 1]  >> 6) != id) gap = 1;
            if (x < LW - 1 && (s_mask[o + 1]  >> 6) && (s_mask[o + 1]  >> 6) != id) gap = 1;
            if (y > 0      && (s_mask[o - LW] >> 6) && (s_mask[o - LW] >> 6) != id) gap = 1;
            if (y < LH - 1 && (s_mask[o + LW] >> 6) && (s_mask[o + LW] >> 6) != id) gap = 1;
            if (gap) s_mask[o] = 255;
        }
    }
}

/* ------------------------------------------------------------ 初始化 */
void cf_default_cfg(cf_cfg_t *c)
{
    c->heat   = 215;
    c->base_w = 70;
    c->cool   = 1;
    c->lat    = 1;
    c->breath = 140;
    c->wind   = 2;
    c->sparks = 26;
    c->theme  = 0;
    c->logs   = 1;
    c->stars  = 1;
    c->dither = 1;
}

static int s_tables;

static void free_tables(void)
{
    free(s_mask);
    free(s_rnd);
    free(s_glow);
    free(s_wind);
    free(s_pal);
    free(s_spark);
    s_mask = NULL;
    s_rnd = NULL;
    s_glow = NULL;
    s_wind = NULL;
    s_pal = NULL;
    s_spark = NULL;
}

static int alloc_tables(void)
{
    s_mask = (uint8_t *)malloc(LW * LH);
    s_rnd = (uint8_t *)malloc(RND_N);
    s_glow = (uint8_t *)malloc(GLO_N);
    s_wind = (int16_t *)malloc(sizeof(int16_t) * FH);
    s_pal = (uint16_t *)malloc(sizeof(uint16_t) * 256);
    s_spark = (spark_t *)malloc(sizeof(spark_t) * SPK_MAX);
    if (!s_mask || !s_rnd || !s_glow || !s_wind || !s_pal || !s_spark) {
        free_tables();
        return 0;
    }
    return 1;
}

static void init_tables(void)
{
    uint32_t s = 2463534242u;
    for (int i = 0; i < RND_N; i++) {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        s_rnd[i] = (uint8_t)((s >> 16) & 255);
    }
    for (int i = 0; i < GLO_N; i++) {
        s_glow[i] = (uint8_t)(28500 / (1900 + (i << GLO_S)));
    }
    s_seed = 1;
    bake_logs();
    cf_set_palette(0);
    s_tables = 1;
}

static void reset_sparks(void)
{
    for (int i = 0; i < SPK_MAX; i++) {
        s_spark[i].a = 99; s_spark[i].l = 1;
        s_spark[i].x = s_spark[i].y = s_spark[i].vx = s_spark[i].vy = 0;
    }
}

int cf_acquire(void)
{
    if (!s_tables) {
        if (!alloc_tables()) {
            return 0;
        }
        init_tables();
    }
    if (s_field) {
        return 1;
    }
    s_field = (uint8_t *)malloc(FW * FH);
    if (!s_field) {
        return 0;
    }
    memset(s_field, 0, FW * FH);
    reset_sparks();
    return 1;
}

void cf_release(void)
{
    free(s_field);
    s_field = NULL;
    free_tables();
    s_tables = 0;
}

/* ------------------------------------------------------------ 热场推进 */
void cf_step(uint32_t t, const cf_cfg_t *c)
{
    if (!s_field) {
        return;
    }
    /* 整体亮度闪动 224..256 */
    const int fl = 240 + ((cf_sin(t * 41u) * 16 + cf_sin(t * 97u) * 10) >> 4);
    const int cx = FW >> 1, cw = c->base_w;
    int x, y;

    /* 风：每行累积横移（越高摆幅越大） */
    for (y = 0; y < FH; y++) {
        const int hf = FH - 1 - y;
        s_wind[y] = (int16_t)((cf_sin(t * 26u + (uint32_t)y * 700u) * ((hf * hf) >> 6) * c->wind) >> 18);
    }

    /* 火源：最底一行 */
    {
        const int rowB = (FH - 1) * FW;
        for (x = 0; x < FW; x++) {
            const int dx = x - cx, ad = dx < 0 ? -dx : dx;
            if (ad < cw) {
                const int e = 255 - ((ad * 255) / cw);
                int w = cf_sin((uint32_t)x * 2400u + t * 420u)
                      + (cf_sin((uint32_t)x * 4600u + t * 700u) >> 1);
                w = 128 + ((w * c->breath) >> 13);
                int h = (((e * w) >> 8) * c->heat) >> 8;
                h += (int)(cf_rand((uint32_t)x * 3u + t * 11u) & 31) - 12;
                h = (h * fl) >> 8;
                s_field[rowB + x] = (uint8_t)(h < 0 ? 0 : (h > 255 ? 255 : h));
            } else {
                s_field[rowB + x] = 0;
            }
        }
    }

    /* 自下而上：热量上升 + 抖动 + 侧向冷却 */
    for (y = FH - 2; y >= 0; y--) {
        const int ofs = s_wind[y] - s_wind[y + 1];
        const int row = y * FW, rowb = (y + 1) * FW;
        for (x = 0; x < FW; x++) {
            const uint8_t r = cf_rand((uint32_t)x * 5u + (uint32_t)y * 37u + t * 7u);
            const int jit = ((r & 2) ? 1 : 0) - ((r & 1) ? 1 : 0);
            int sx = x + ofs + jit;
            if (sx < 0) sx += FW; else if (sx >= FW) sx -= FW;
            int v = s_field[rowb + sx];
            const int dx2 = x - cx, ad2 = dx2 < 0 ? -dx2 : dx2;
            v -= c->cool + ((r >> 2) & 1) + ((ad2 * ad2 * c->lat) >> 9);
            s_field[row + x] = (uint8_t)(v > 0 ? v : 0);
        }
    }
}

/* ------------------------------------------------------------ 火星 */
static void sparks(uint32_t t, const cf_cfg_t *c, uint16_t *dst)
{
    for (int i = 0; i < c->sparks; i++) {
        spark_t *s = &s_spark[i];
        s->a++;
        if (s->a >= s->l) {
            s->x  = 30720 + (((int32_t)(cf_rndn() & 255) - 128) * 90);
            s->y  = (200 + (int32_t)(cf_rndn() & 7) - 3) << 8;
            s->vx = ((int32_t)(cf_rndn() & 255) - 128) * 2;
            s->vy = -(180 + (int32_t)(cf_rndn() & 127));
            s->l  = (int16_t)(40 + (cf_rndn() & 63));
            s->a  = 0;
        }
        s->vy -= 3;
        s->x += s->vx + ((cf_sin(t * 9u + (uint32_t)i * 137u + (uint32_t)s->a * 41u) * 128) >> 12);
        s->y += s->vy;

        const int px = s->x >> 8, py = s->y >> 8;
        if (px < 4 || px > 235 || py < 6 || py > 238) continue;
        const int h01 = ((s->l - s->a) * 256) / s->l;
        int idx = 56 + ((h01 * h01 * 180) >> 16);
        if (((t * 7u + (uint32_t)i * 31u) & 15) < 2) idx -= 30;
        dst[py * SCR + px] = s_pal[(uint8_t)idx];
        if (h01 > 150) dst[py * SCR + px + 1] = s_pal[(uint8_t)(idx - 2)];
    }
}

/* ------------------------------------------------------------ 合成一帧 */
void cf_render(uint32_t t, const cf_cfg_t *c, uint16_t *dst)
{
    int x, y, o;
    if (!s_field || !dst) {
        return;
    }

    /* 夜空 + 径向暖光（查表，热路径里没有除法） */
    for (y = 0; y < SCR; y++) {
        const int dy = (y - 210) * 2;
        for (x = 0; x < SCR; x++) {
            o = y * SCR + x;
            const int dx = x - 120;
            const int d2 = dx * dx + dy * dy * 2;
            const int di = d2 >> GLO_S;
            int gi = (di > GLO_N - 1) ? 0 : s_glow[di];
            if (y >= 196) gi += 3;
            const int gd = gi;                       /* 未抖动值决定走夜空还是暖光 */
            if (c->dither && gd >= 2 &&
                (cf_rand((uint32_t)x * 5u + (uint32_t)y * 11u) & 3) == 0) gi++;
            if (gi > 15) gi = 15;
            if (y < 196 && gd <= 1) {
                dst[o] = s_pal[(uint8_t)((y * 16) / 196)];
            } else {
                dst[o] = s_pal[(uint8_t)(16 + gi)];
            }
        }
    }

    /* 星 */
    if (c->stars) {
        for (int i = 0; i < 20; i++) {
            const int sx = (int)((cf_rand((uint32_t)i * 37u) * 236u) / 256u) + 2;
            const int sy = (int)((cf_rand((uint32_t)i * 53u + 7u) * 132u) / 256u) + 2;
            int b = 48 + (cf_rand((uint32_t)i * 11u + 3u) & 3);
            if (((t + (uint32_t)i * 13u) & 63) < 3) b--;
            dst[sy * SCR + sx] = s_pal[(uint8_t)b];
            if (b >= 50) dst[sy * SCR + sx + 1] = s_pal[(uint8_t)(b - 1)];
        }
    }

    /* 火焰 */
    for (y = 0; y < FH; y++) {
        const int sy = y + FSY;
        if (sy >= SCR) continue;
        const uint8_t *src = &s_field[y * FW];
        uint16_t *row = &dst[sy * SCR + FSX];
        for (x = 0; x < FW; x++) {
            const int h = src[x];
            if (h < TH) continue;
            int idx = 56 + (((h - TH) * 199) / (255 - TH));
            if (idx > 255) idx = 255;
            row[x] = s_pal[(uint8_t)idx];
        }
    }

    /* 木柴：剪影 + 顶缘受火光照亮 + 缝隙 */
    if (c->logs) {
        for (y = 0; y < LH; y++) {
            const int ly = y + LY;
            if (ly >= SCR) continue;
            for (x = 0; x < LW; x++) {
                const uint8_t m = s_mask[y * LW + x];
                if (!m) continue;
                const int lx = x + LX;
                if (m == 255) { dst[ly * SCR + lx] = s_pal[32]; continue; }
                const int fx = lx - FSX, fy = ly - FSY;
                int hot = 0;
                if (fx >= 0 && fx < FW && fy >= 0 && fy < FH) hot = s_field[fy * FW + fx];
                const int top = (y == 0) || ((s_mask[(y - 1) * LW + x] >> 6) != (m >> 6));
                const int grain = cf_rand((uint32_t)x * 5u + (uint32_t)y * 7u) & 15;
                int li;
                if (top) li = 37 + ((hot * 8) >> 8) + ((grain * 2) >> 4) + (((m & 63) * 4) >> 6);
                else     li = 33 + (((m & 63) * 6) >> 6) + ((grain * 2) >> 4) + ((hot * 8) >> 8);
                dst[ly * SCR + lx] = s_pal[(uint8_t)(li > 47 ? 47 : li)];
            }
        }
    }

    sparks(t, c, dst);
}
