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
 * 热场只在火苗场景里申请。分辨率减半后整场不到 8KB，再拆成小块，
 * 联网后剩余堆不够 27KB 时也能画出来。绘制时再拉回原来的屏幕范围。
 * 调色板、暖光、随机和木柴是固定表，放在闪存里。
 * 颜色直接写进已有的 RGB565 帧缓冲，不再另留整屏索引。
 */
#include <stdlib.h>
#include <string.h>

#include "campfire_fx.h"
#include "campfire_tables.h"

/* ------------------------------------------------------------ 几何常量 */
#define SCR      CF_W
#define FW       80                  /* 火场宽，绘制时拉到 160 */
#define FH       80                  /* 火场高，绘制时拉到整屏高 */
#define FSX      40                  /* 火场在屏幕上的左边 */
#define FSW      160                 /* 火场在屏幕上的宽度 */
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
#define kBands   4
#define kBandRows (FH / kBands)
static uint8_t *s_band[kBands];
static uint32_t s_seed = 1;

static uint8_t *FieldRow(int y)
{
    return s_band[y / kBandRows] + (y % kBandRows) * FW;
}

static int FieldReady(void)
{
    return s_band[0] != NULL;
}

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
/* 查表正弦：参数是 Q16 相位（低 16 位有效），返回 Q12 */
static inline int32_t cf_sin(uint32_t p16)
{
    const uint32_t p = p16 & 0xFFFFu;
    const uint32_t i = p >> 8;
    const int32_t a = S_SIN[i], b = S_SIN[(i + 1) & 255];
    return a + (((b - a) * (int32_t)(p & 255)) >> 8);
}

static inline uint8_t cf_rand(uint32_t i) { return kCfRnd[i & (RND_N - 1)]; }

/* 下一个随机数（稀疏火星用），返回 0..0x7FFFFF */
static inline uint32_t cf_rndn(void)
{
    s_seed = (uint32_t)(s_seed * 1103515245u + 12345u) & 0x7FFFFFFFu;
    return s_seed >> 8;
}

/* 火根（第一档看得见的火）色相。网页选的颜色相对它旋转，亮度和白芯不动。 */
#define CF_REF_HUE 7

static uint16_t s_bank[2][256];
static const uint16_t * volatile s_use = kCfPal;
static int s_fill = 0;

static void to_hsv(int r, int g, int b, int *h, int *s, int *v)
{
    int mx = r, mn = r;
    if (g > mx) mx = g;
    if (b > mx) mx = b;
    if (g < mn) mn = g;
    if (b < mn) mn = b;
    const int d = mx - mn;
    *v = mx;
    *s = mx ? d * 255 / mx : 0;
    if (!d) {
        *h = 0;
        return;
    }
    int hue;
    if (mx == r) hue = (g - b) * 60 / d;
    else if (mx == g) hue = 120 + (b - r) * 60 / d;
    else hue = 240 + (r - g) * 60 / d;
    if (hue < 0) hue += 360;
    *h = hue;
}

static void from_hsv(int h, int s, int v, int *r, int *g, int *b)
{
    h %= 360;
    if (h < 0) h += 360;
    const int c = v * s / 255;
    const int region = h / 60;
    const int f = h % 60;
    const int x = c * ((region & 1) ? (60 - f) : f) / 60;
    const int m = v - c;
    int rr = 0, gg = 0, bb = 0;
    switch (region) {
    case 0: rr = c; gg = x; break;
    case 1: rr = x; gg = c; break;
    case 2: gg = c; bb = x; break;
    case 3: gg = x; bb = c; break;
    case 4: rr = x; bb = c; break;
    default: rr = c; bb = x; break;
    }
    *r = rr + m;
    *g = gg + m;
    *b = bb + m;
}

static void unpack565(uint16_t c, int *r, int *g, int *b)
{
    *r = ((c >> 11) & 31) * 255 / 31;
    *g = ((c >> 5) & 63) * 255 / 63;
    *b = (c & 31) * 255 / 31;
}

static uint16_t pack565(int r, int g, int b)
{
    if (r < 0) r = 0;
    else if (r > 255) r = 255;
    if (g < 0) g = 0;
    else if (g > 255) g = 255;
    if (b < 0) b = 0;
    else if (b > 255) b = 255;
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

void cf_set_color(uint8_t r, uint8_t g, uint8_t b)
{
    int h, s, v;
    to_hsv(r, g, b, &h, &s, &v);
    if (s < 28 || h == CF_REF_HUE) {
        s_use = kCfPal;
        return;
    }
    const int delta = h - CF_REF_HUE;
    uint16_t *dst = s_bank[s_fill];
    for (int i = 0; i < 256; i++) {
        dst[i] = kCfPal[i];
        const int band = (i >= 16 && i <= 31) || i >= 56;
        if (!band) continue;
        int pr, pg, pb, ph, ps, pv;
        unpack565(kCfPal[i], &pr, &pg, &pb);
        to_hsv(pr, pg, pb, &ph, &ps, &pv);
        if (ps < 12) continue;
        int nh = ph + delta;
        if (nh >= 360) nh -= 360;
        else if (nh < 0) nh += 360;
        from_hsv(nh, ps, pv, &pr, &pg, &pb);
        dst[i] = pack565(pr, pg, pb);
    }
    __asm__ __volatile__("" ::: "memory");
    s_use = dst;
    s_fill ^= 1;
}

void cf_default_cfg(cf_cfg_t *c)
{
    c->heat   = 215;
    c->base_w = 35;
    c->cool   = 2;
    c->lat    = 1;
    c->breath = 140;
    c->wind   = 2;
    c->sparks = 26;
    c->theme  = 0;
    c->logs   = 1;
    c->stars  = 1;
    c->dither = 1;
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
    int i;
    if (!s_spark) {
        s_spark = (spark_t *)malloc(sizeof(spark_t) * SPK_MAX);
        if (!s_spark) {
            return 0;
        }
    }
    if (FieldReady()) {
        return 1;
    }
    for (i = 0; i < kBands; i++) {
        s_band[i] = (uint8_t *)malloc((size_t)kBandRows * FW);
        if (!s_band[i]) {
            cf_release();
            return 0;
        }
        memset(s_band[i], 0, (size_t)kBandRows * FW);
    }
    s_seed = 1;
    reset_sparks();
    return 1;
}

void cf_release(void)
{
    int i;
    for (i = 0; i < kBands; i++) {
        free(s_band[i]);
        s_band[i] = NULL;
    }
    free(s_spark);
    s_spark = NULL;
}

/* ------------------------------------------------------------ 热场推进 */
void cf_step(uint32_t t, const cf_cfg_t *c)
{
    if (!FieldReady()) {
        return;
    }
    /* 整体亮度闪动 224..256 */
    const int fl = 240 + ((cf_sin(t * 41u) * 16 + cf_sin(t * 97u) * 10) >> 4);
    const int cx = FW >> 1, cw = c->base_w;
    int x, y;
    int16_t wind[FH];

    /* 风：每行累积横移（越高摆幅越大）。每帧重算，不占堆。 */
    for (y = 0; y < FH; y++) {
        const int hf = FH - 1 - y;
        wind[y] = (int16_t)((cf_sin(t * 26u + (uint32_t)y * 700u) * ((hf * hf) >> 4) * c->wind) >> 18);
    }

    /* 火源：最底一行 */
    {
        for (x = 0; x < FW; x++) {
            const int dx = x - cx, ad = dx < 0 ? -dx : dx;
            if (ad < cw) {
                const int e = 255 - ((ad * 255) / cw);
                int w = cf_sin((uint32_t)x * 4800u + t * 420u)
                      + (cf_sin((uint32_t)x * 9200u + t * 700u) >> 1);
                w = 128 + ((w * c->breath) >> 13);
                int h = (((e * w) >> 8) * c->heat) >> 8;
                h += (int)(cf_rand((uint32_t)x * 3u + t * 11u) & 31) - 12;
                h = (h * fl) >> 8;
                FieldRow(FH - 1)[x] = (uint8_t)(h < 0 ? 0 : (h > 255 ? 255 : h));
            } else {
                FieldRow(FH - 1)[x] = 0;
            }
        }
    }

    /* 自下而上：热量上升 + 抖动 + 侧向冷却 */
    for (y = FH - 2; y >= 0; y--) {
        const int ofs = wind[y] - wind[y + 1];
        for (x = 0; x < FW; x++) {
            const uint8_t r = cf_rand((uint32_t)x * 5u + (uint32_t)y * 37u + t * 7u);
            const int jit = ((r & 2) ? 1 : 0) - ((r & 1) ? 1 : 0);
            int sx = x + ofs + jit;
            if (sx < 0) sx += FW; else if (sx >= FW) sx -= FW;
            int v = FieldRow(y + 1)[sx];
            const int dx2 = x - cx, ad2 = dx2 < 0 ? -dx2 : dx2;
            /* 上半段少收一点侧向冷却，火舌到顶时还占得住宽度 */
            int lat = (ad2 * ad2 * c->lat) >> 7;
            if (y < (FH >> 1)) lat >>= 1;
            v -= c->cool + ((r >> 2) & 1) + lat;
            FieldRow(y)[x] = (uint8_t)(v > 0 ? v : 0);
        }
    }
}

/* ------------------------------------------------------------ 火星 */
static void sparks(uint32_t t, const cf_cfg_t *c, uint16_t *dst, const uint16_t *pal)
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
        dst[py * SCR + px] = pal[(uint8_t)idx];
        if (h01 > 150) dst[py * SCR + px + 1] = pal[(uint8_t)(idx - 2)];
    }
}

/* ------------------------------------------------------------ 合成一帧 */
void cf_render(uint32_t t, const cf_cfg_t *c, uint16_t *dst)
{
    int x, y, o;
    const uint16_t *pal = s_use;
    if (!FieldReady() || !dst) {
        return;
    }

    /* 暖光铺到屏幕上沿。原先 y<196 且几乎没光时改画夜空，那档颜色近乎纯黑，顶部像空的。 */
    for (y = 0; y < SCR; y++) {
        const int dy = y - 170;
        const int ramp = y * 6;
        const int floor_g = 8 + ramp / SCR;
        const int frac = ramp % SCR;
        for (x = 0; x < SCR; x++) {
            o = y * SCR + x;
            const int dx = x - 120;
            const int d2 = dx * dx + dy * dy;
            const int di = d2 >> GLO_S;
            int gi = (di > GLO_N - 1) ? 0 : kCfGlow[di];
            int floor = floor_g;
            if (floor < 15 &&
                (int)cf_rand((uint32_t)x * 13u + (uint32_t)y * 29u) * SCR < frac * 256) {
                floor++;
            }
            if (gi < floor) gi = floor;
            if (c->dither && (cf_rand((uint32_t)x * 5u + (uint32_t)y * 11u) & 3) == 0) gi++;
            if (gi > 15) gi = 15;
            dst[o] = pal[(uint8_t)(16 + gi)];
        }
    }

    /* 星 */
    if (c->stars) {
        for (int i = 0; i < 20; i++) {
            const int sx = (int)((cf_rand((uint32_t)i * 37u) * 236u) / 256u) + 2;
            const int sy = (int)((cf_rand((uint32_t)i * 53u + 7u) * 132u) / 256u) + 2;
            int b = 48 + (cf_rand((uint32_t)i * 11u + 3u) & 3);
            if (((t + (uint32_t)i * 13u) & 63) < 3) b--;
            dst[sy * SCR + sx] = pal[(uint8_t)b];
            if (b >= 50) dst[sy * SCR + sx + 1] = pal[(uint8_t)(b - 1)];
        }
    }

    /* 火焰：半分辨率热场拉回原来的 160×240 区域，火舌顶到屏幕上沿 */
    for (int sy = 0; sy < SCR; sy++) {
        const int fy = (sy * FH) / SCR;
        const uint8_t *src = FieldRow(fy);
        for (int sx = 0; sx < FSW; sx++) {
            const int h = src[(sx * FW) / FSW];
            if (h < TH) continue;
            int idx = 56 + (((h - TH) * 199) / (255 - TH));
            if (idx > 255) idx = 255;
            /* 色带开头几档是黑的，盖上去会在暖底上挖出黑洞 */
            if (idx < 64) continue;
            dst[sy * SCR + FSX + sx] = pal[(uint8_t)idx];
        }
    }

    /* 木柴：剪影 + 顶缘受火光照亮 + 缝隙 */
    if (c->logs) {
        for (y = 0; y < LH; y++) {
            const int ly = y + LY;
            if (ly >= SCR) continue;
            for (x = 0; x < LW; x++) {
                const uint8_t m = kCfMask[y * LW + x];
                if (!m) continue;
                const int lx = x + LX;
                if (m == 255) { dst[ly * SCR + lx] = pal[32]; continue; }
                const int fx = ((lx - FSX) * FW) / FSW, fy = (ly * FH) / SCR;
                int hot = 0;
                if (lx >= FSX && fx >= 0 && fx < FW && fy >= 0 && fy < FH) hot = FieldRow(fy)[fx];
                const int top = (y == 0) || ((kCfMask[(y - 1) * LW + x] >> 6) != (m >> 6));
                const int grain = cf_rand((uint32_t)x * 5u + (uint32_t)y * 7u) & 15;
                int li;
                if (top) li = 37 + ((hot * 8) >> 8) + ((grain * 2) >> 4) + (((m & 63) * 4) >> 6);
                else     li = 33 + (((m & 63) * 6) >> 6) + ((grain * 2) >> 4) + ((hot * 8) >> 8);
                dst[ly * SCR + lx] = pal[(uint8_t)(li > 47 ? 47 : li)];
            }
        }
    }

    sparks(t, c, dst, pal);
}
