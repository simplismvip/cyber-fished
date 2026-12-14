#!/usr/bin/env python3
"""大红花预览：黑底，花和太阳不描边。茎是弯的，叶子从茎上长出，星星会闪。"""

from __future__ import annotations

import math
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
W = H = 240
SCALE = 3
FRAMES = 48
PIVOT_X = 120
PIVOT_Y = 232

RED = (220, 36, 36)
YELLOW = (255, 210, 48)
GREEN = (46, 168, 78)
LEAF = (58, 176, 82)
VEIN = (24, 110, 52)
SUN = (255, 156, 32)
RAY = (255, 186, 64)
STAR = (255, 214, 72)

# 背景小星星：(x, y, 相位, 最大半径)
STARS = (
    (188, 28, 0, 3),
    (214, 78, 18, 2),
    (168, 96, 36, 1),
    (206, 150, 8, 2),
    (22, 188, 28, 2),
    (48, 214, 44, 1),
    (196, 206, 12, 1),
)


def q(color: tuple[int, int, int]) -> tuple[int, int, int]:
    r, g, b = color
    return (r & 0xF8, g & 0xFC, b & 0xF8)


def plot(buf: bytearray, x: int, y: int, color: tuple[int, int, int]) -> None:
    if 0 <= x < W and 0 <= y < H:
        i = (y * W + x) * 3
        r, g, b = q(color)
        buf[i] = r
        buf[i + 1] = g
        buf[i + 2] = b


def disc(buf: bytearray, cx: int, cy: int, r: int, color: tuple[int, int, int]) -> None:
    if r <= 0:
        plot(buf, cx, cy, color)
        return
    r2 = r * r
    for y in range(cy - r, cy + r + 1):
        yy = (y - cy) * (y - cy)
        for x in range(cx - r, cx + r + 1):
            if (x - cx) * (x - cx) + yy <= r2:
                plot(buf, x, y, color)


def swing(x: float, y: float, ang: float) -> tuple[int, int]:
    dx = x - PIVOT_X
    dy = y - PIVOT_Y
    c = math.cos(ang)
    s = math.sin(ang)
    return int(PIVOT_X + dx * c - dy * s), int(PIVOT_Y + dx * s + dy * c)


def ellipse(buf: bytearray, cx: float, cy: float, rx: float, ry: float, tilt: float, fill: tuple[int, int, int]) -> None:
    c = math.cos(tilt)
    s = math.sin(tilt)
    bound = int(max(rx, ry) + 2)
    ox = int(cx)
    oy = int(cy)
    for y in range(-bound, bound + 1):
        for x in range(-bound, bound + 1):
            lx = x * c + y * s
            ly = -x * s + y * c
            if (lx * lx) / (rx * rx) + (ly * ly) / (ry * ry) <= 1:
                plot(buf, ox + x, oy + y, fill)


def stem_at(t: float) -> tuple[float, float, float]:
    """t=0 在花心下方，t=1 在画面底。茎向一侧弯，并返回切线角。"""
    y = 132 + t * (PIVOT_Y - 132)
    x = 116 + math.sin(t * math.pi) * 10
    dx = math.cos(t * math.pi) * 16 * math.pi
    dy = PIVOT_Y - 124
    return x, y, math.atan2(dy, dx)


def draw_stem(buf: bytearray, ang: float) -> None:
    steps = 48
    for i in range(steps + 1):
        t = i / steps
        x, y, _ = stem_at(t)
        sx, sy = swing(x, y, ang)
        radius = 7 + int(math.sin(t * math.pi) * 2)
        disc(buf, sx, sy, radius, GREEN)


def leaf_geom(t: float, side: int) -> tuple[float, float, float, float, float]:
    x, y, _ = stem_at(t)
    # 屏幕 y 向下，负角让远离茎的叶尖朝上。
    direction = -0.7 if side > 0 else math.pi + 0.7
    reach = 52
    tip_x = x + math.cos(direction) * reach
    tip_y = y + math.sin(direction) * reach
    return x, y, tip_x, tip_y, direction


def draw_leaf(buf: bytearray, t: float, side: int, ang: float) -> None:
    root_x, root_y, tip_x, tip_y, direction = leaf_geom(t, side)
    mx = root_x + (tip_x - root_x) * 0.58
    my = root_y + (tip_y - root_y) * 0.58
    cx, cy = swing(mx, my, ang)
    ellipse(buf, cx, cy, 28, 13, direction + ang, LEAF)


def draw_vein(buf: bytearray, t: float, side: int, ang: float) -> None:
    root_x, root_y, tip_x, tip_y, _ = leaf_geom(t, side)
    x0, y0 = swing(root_x + (tip_x - root_x) * 0.22, root_y + (tip_y - root_y) * 0.22, ang)
    x1, y1 = swing(root_x + (tip_x - root_x) * 0.78, root_y + (tip_y - root_y) * 0.78, ang)
    steps = max(abs(x1 - x0), abs(y1 - y0), 1)
    for i in range(steps + 1):
        u = i / steps
        disc(buf, int(x0 + (x1 - x0) * u), int(y0 + (y1 - y0) * u), 1, VEIN)


def draw_bloom(buf: bytearray, ang: float) -> None:
    # 花瓣圆心拉得够开，中间才露出黑缝，五片才分得开。
    for i in range(5):
        petal = -math.pi / 2 + i * math.tau / 5
        px, py = swing(120 + math.cos(petal) * 34, 78 + math.sin(petal) * 34, ang)
        disc(buf, px, py, 26, RED)
    hx, hy = swing(120, 78, ang)
    disc(buf, hx, hy, 14, YELLOW)


def mini_flower(buf: bytearray, cx: int, cy: int) -> None:
    for i in range(5):
        petal = -math.pi / 2 + i * math.tau / 5
        disc(buf, int(cx + math.cos(petal) * 5), int(cy + math.sin(petal) * 5), 3, YELLOW)
    disc(buf, cx, cy, 2, SUN)


def sun(buf: bytearray, spin: float) -> None:
    cx, cy, body = 42, 36, 12
    for i in range(8):
        ray = spin + i * math.tau / 8
        x0 = cx + math.cos(ray) * (body + 3)
        y0 = cy + math.sin(ray) * (body + 3)
        x1 = cx + math.cos(ray) * (body + 12)
        y1 = cy + math.sin(ray) * (body + 12)
        steps = 12
        for s in range(steps + 1):
            u = s / steps
            disc(buf, int(x0 + (x1 - x0) * u), int(y0 + (y1 - y0) * u), 1, RAY)
    disc(buf, cx, cy, body, SUN)


def twinkle(buf: bytearray, frame: int) -> None:
    for x, y, phase, radius in STARS:
        wave = (frame * 2 + phase) & 63
        up = wave if wave < 32 else 63 - wave
        bri = 50 + up * 6
        color = (bri, bri * 5 // 6, bri // 3)
        arm = radius if bri < 170 else radius + 1
        for i in range(-arm, arm + 1):
            plot(buf, x + i, y, color)
            plot(buf, x, y + i, color)
        if bri > 150:
            plot(buf, x - 1, y - 1, color)
            plot(buf, x + 1, y - 1, color)
            plot(buf, x - 1, y + 1, color)
            plot(buf, x + 1, y + 1, color)


def frame(i: int) -> Image.Image:
    buf = bytearray(W * H * 3)
    ang = math.sin(i * math.tau / FRAMES) * 0.12
    sun(buf, i * math.tau / FRAMES * 0.5)
    twinkle(buf, i)
    mini_flower(buf, 22, 150)
    draw_stem(buf, ang)
    draw_leaf(buf, 0.46, -1, ang)
    draw_leaf(buf, 0.54, 1, ang)
    draw_vein(buf, 0.46, -1, ang)
    draw_vein(buf, 0.54, 1, ang)
    draw_bloom(buf, ang)
    img = Image.frombytes("RGB", (W, H), bytes(buf))
    return img.resize((W * SCALE, H * SCALE), Image.NEAREST)


def main() -> None:
    frames = [frame(i) for i in range(FRAMES)]
    out = ROOT / "preview" / "cand_flower.gif"
    base = frames[0].quantize(colors=32, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    pal = [shot.quantize(palette=base, dither=Image.Dither.NONE) for shot in frames]
    pal[0].save(out, save_all=True, append_images=pal[1:], duration=70, loop=0, optimize=True, disposal=2)
    print(out)


if __name__ == "__main__":
    main()
