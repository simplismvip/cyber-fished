#!/usr/bin/env python3
"""分层圣诞树预览，树顶灯闪烁。写入 preview/tree.gif。"""

from __future__ import annotations

import math
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "preview" / "tree.gif"
W = H = 240
TW = TH = 64
TOP = 6
BOT = 60
BULBS = 36
FLAKES = 24
SCALE = 3
OX = (W - TW * SCALE) // 2
OY = (H - TH * SCALE) // 2 + 8
BRIGHT = 220
COLS = (
    (255, 214, 150),
    (255, 96, 72),
    (255, 186, 90),
    (130, 220, 255),
)


def sin_q15(angle: int) -> int:
    return int(round(math.sin((angle & 65535) * math.tau / 65536) * 32767))


def tint_of(i: int) -> int:
    x = (i * 0x45D9F3B) & 0xFFFFFFFF
    x ^= x >> 16
    return x & 255


def bough_half(y: int) -> int:
    """五层枝，每层从窄收到宽，层与层之间收一下，边缘再错开一格。"""
    if y < TOP or y > BOT:
        return 0
    t = y - TOP
    span = BOT - TOP
    layers = 5
    layer = min(layers - 1, t * layers // span)
    start = layer * span // layers
    end = (layer + 1) * span // layers
    pos = t - start
    lh = max(1, end - start)
    w0 = 1 + layer * 3
    w1 = 5 + layer * 5
    hw = w0 + (w1 - w0) * pos // lh
    if layer > 0 and pos < 2:
        hw = max(1, w0 - 1)
    hw += (tint_of(y * 13 + 5) % 3) - 1
    return hw if hw > 0 else 1


def rgb565(r: int, g: int, b: int) -> tuple[int, int, int]:
    r5 = (r & 0xF8) >> 3
    g6 = (g & 0xFC) >> 2
    b5 = b >> 3
    return (r5 << 3) | (r5 >> 2), (g6 << 2) | (g6 >> 4), (b5 << 3) | (b5 >> 2)


class Rng:
    def __init__(self) -> None:
        self.s = 0x1234567

    def u8(self) -> int:
        self.s = (self.s ^ (self.s << 13)) & 0xFFFFFFFF
        self.s = (self.s ^ (self.s >> 17)) & 0xFFFFFFFF
        self.s = (self.s ^ (self.s << 5)) & 0xFFFFFFFF
        return (self.s >> 16) & 255


def plot_cell(buf: bytearray, x: int, y: int, r: int, g: int, b: int) -> None:
    if not (0 <= x < TW and 0 <= y < TH):
        return
    r, g, b = rgb565(r, g, b)
    x0 = OX + x * SCALE
    y0 = OY + y * SCALE
    for dy in range(SCALE):
        row = ((y0 + dy) * W + x0) * 3
        for dx in range(SCALE):
            i = row + dx * 3
            buf[i] = r
            buf[i + 1] = g
            buf[i + 2] = b


def plot_blend(buf: bytearray, x: int, y: int, alpha: int) -> None:
    if not (0 <= x < W and 0 <= y < H) or alpha <= 0:
        return
    if alpha > 255:
        alpha = 255
    i = (y * W + x) * 3
    dr, dg, db = buf[i], buf[i + 1], buf[i + 2]
    r, g, b = rgb565(
        (255 * alpha + dr * (255 - alpha)) >> 8,
        (255 * alpha + dg * (255 - alpha)) >> 8,
        (255 * alpha + db * (255 - alpha)) >> 8,
    )
    buf[i] = r
    buf[i + 1] = g
    buf[i + 2] = b


def plot_flake(buf: bytearray, x: int, y: int, alpha: int) -> None:
    plot_blend(buf, x, y, alpha)
    halo = alpha // 4
    plot_blend(buf, x - 1, y, halo)
    plot_blend(buf, x + 1, y, halo)
    plot_blend(buf, x, y - 1, halo)
    plot_blend(buf, x, y + 1, halo)


def snow_alpha(y: int) -> int:
    if y < 16:
        return y * 255 // 16
    if y < 150:
        return 255
    if y >= 228:
        return 0
    return (228 - y) * 255 // 78


def main() -> None:
    half = bough_half
    rng = Rng()
    bulbs = []
    for i in range(BULBS):
        y = TOP + 2 + (i * (BOT - TOP - 4)) // (BULBS - 1)
        hw = half(y) - 1
        ang = (i * 65536 // 9) & 65535
        dx = (sin_q15(ang) * hw) >> 15
        x = 32 + dx
        x = 0 if x < 0 else (TW - 1 if x >= TW else x)
        bulbs.append((x, y, (i * 24) & 255, COLS[i & 3]))
    flakes = []
    for _ in range(FLAKES):
        flakes.append(
            [
                (6 + rng.u8() % 228) << 4,
                (12 + rng.u8() % 160) << 4,
                (rng.u8() << 8) | rng.u8(),
                1400 + (rng.u8() << 3),
                (rng.u8() % 9) - 4,
                8 + (rng.u8() % 8),
            ]
        )

    frames: list[Image.Image] = []
    tick = 0
    for _ in range(96):
        buf = bytearray(W * H * 3)
        for y in range(TH):
            for x in range(TW):
                i = y * TW + x
                trunk = BOT < y < TH and abs(x - 32) <= 2
                hw = half(y)
                leaf = TOP <= y <= BOT and abs(x - 32) <= hw
                if trunk:
                    plot_cell(buf, x, y, 0x4E, 0x34, 0x1C)
                elif leaf:
                    tint = tint_of(i)
                    tw = sin_q15(tick * 3 + tint * 256)
                    depth = abs(x - 32)
                    rim = depth * 18 // max(hw, 1)
                    v = 18 + tint // 8 + rim + (26 if tw > 20000 else 0)
                    plot_cell(buf, x, y, v * 3 // 10, v + 26, v // 4)
        for x, y, ph, col in bulbs:
            phase = ((tick >> 1) + ph) & 63
            level = 255 if phase < 10 else (170 if phase < 14 else 78)
            gain = level * BRIGHT // 255
            plot_cell(buf, x, y, col[0] * gain // 255, col[1] * gain // 255, col[2] * gain // 255)
        sx, sy = TW // 2, TOP - 3
        phase = (tick >> 1) & 63
        star = 255 if phase < 10 else (150 if phase < 14 else 42)
        for d in range(-2, 3):
            plot_cell(buf, sx, sy + d, star, star * 3 // 4, star // 2)
            plot_cell(buf, sx + d, sy, star, star * 3 // 4, star // 2)
            if d:
                plot_cell(buf, sx + d, sy + d, star * 3 // 4, star // 2, star // 3)
        plot_cell(buf, sx, sy, star, star * 246 // 255, star * 210 // 255)
        for flake in flakes:
            flake[2] = (flake[2] + flake[3]) & 65535
            flake[0] += flake[4]
            flake[1] += flake[5]
            if flake[0] < 0:
                flake[0] = 0
            if flake[0] >= (W << 4):
                flake[0] = (W - 1) << 4
            py = flake[1] >> 4
            if py >= 228:
                flake[0] = (6 + rng.u8() % 228) << 4
                flake[4] = (rng.u8() % 9) - 4
                flake[5] = 8 + (rng.u8() % 8)
                flake[2] = (rng.u8() << 8) | rng.u8()
                flake[3] = 1400 + (rng.u8() << 3)
                flake[1] = (2 + rng.u8() % 16) << 4
                continue
            alpha = snow_alpha(py)
            if alpha < 8:
                continue
            px = (flake[0] + (sin_q15(flake[2]) >> 11)) >> 4
            plot_flake(buf, px, py, alpha)
        tick = (tick + 3) & 65535
        frame = Image.frombytes("RGB", (W, H), bytes(buf))
        frames.append(frame.resize((W * 2, H * 2), Image.Resampling.NEAREST))

    OUT.parent.mkdir(parents=True, exist_ok=True)
    frames[0].save(OUT, save_all=True, append_images=frames[1:], duration=50, loop=0, optimize=False)
    print("wrote", OUT, OUT.stat().st_size)


if __name__ == "__main__":
    main()
