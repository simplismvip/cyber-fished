#!/usr/bin/env python3
"""四个候选场景的 240 预览，只出 GIF，不进固件。

颜色按 RGB565 量化，动画周期对齐帧数，上板时同一套整数算法能对上。
"""

from __future__ import annotations

import math
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "preview"
W = H = 240
CX = CY = 120
FRAMES = 64
SCALE = 2

SIN = [int(round(math.sin(i * math.tau / 256) * 127)) for i in range(256)]


def sin256(i: int) -> int:
    return SIN[i & 255]


def q565(r: int, g: int, b: int) -> tuple[int, int, int]:
    return (max(0, min(255, r)) & 0xF8, max(0, min(255, g)) & 0xFC, max(0, min(255, b)) & 0xF8)


def lerp(a: tuple[int, int, int], b: tuple[int, int, int], t: float) -> tuple[int, int, int]:
    if t < 0:
        t = 0
    elif t > 1:
        t = 1
    return (
        int(a[0] + (b[0] - a[0]) * t),
        int(a[1] + (b[1] - a[1]) * t),
        int(a[2] + (b[2] - a[2]) * t),
    )


def blank() -> bytearray:
    return bytearray(W * H * 3)


def put(buf: bytearray, x: int, y: int, color: tuple[int, int, int]) -> None:
    if 0 <= x < W and 0 <= y < H:
        i = (y * W + x) * 3
        r, g, b = q565(*color)
        buf[i] = r
        buf[i + 1] = g
        buf[i + 2] = b


def add(buf: bytearray, x: int, y: int, color: tuple[int, int, int]) -> None:
    if not (0 <= x < W and 0 <= y < H):
        return
    i = (y * W + x) * 3
    r, g, b = q565(*color)
    buf[i] = min(255, buf[i] + r)
    buf[i + 1] = min(255, buf[i + 1] + g)
    buf[i + 2] = min(255, buf[i + 2] + b)


def hline(buf: bytearray, x0: int, x1: int, y: int, color: tuple[int, int, int]) -> None:
    if y < 0 or y >= H:
        return
    if x0 > x1:
        x0, x1 = x1, x0
    x0 = max(0, x0)
    x1 = min(W - 1, x1)
    r, g, b = q565(*color)
    row = y * W * 3
    for x in range(x0, x1 + 1):
        i = row + x * 3
        buf[i] = r
        buf[i + 1] = g
        buf[i + 2] = b


def line(buf: bytearray, x0: int, y0: int, x1: int, y1: int, color: tuple[int, int, int]) -> None:
    dx = abs(x1 - x0)
    dy = abs(y1 - y0)
    sx = 1 if x0 < x1 else -1
    sy = 1 if y0 < y1 else -1
    err = dx - dy
    while True:
        put(buf, x0, y0, color)
        if x0 == x1 and y0 == y1:
            break
        e2 = err * 2
        if e2 > -dy:
            err -= dy
            x0 += sx
        if e2 < dx:
            err += dx
            y0 += sy


def disc(buf: bytearray, cx: int, cy: int, r: int, color: tuple[int, int, int]) -> None:
    r2 = r * r
    for y in range(cy - r, cy + r + 1):
        dy = y - cy
        span = int(math.sqrt(max(0, r2 - dy * dy)))
        hline(buf, cx - span, cx + span, y, color)


def to_image(buf: bytearray) -> Image.Image:
    img = Image.frombytes("RGB", (W, H), bytes(buf))
    return img.resize((W * SCALE, H * SCALE), Image.NEAREST)


def save_gif(frames: list[Image.Image], path: Path) -> None:
    base = frames[0].quantize(colors=48, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    pal = [base]
    for frame in frames[1:]:
        pal.append(frame.quantize(palette=base, dither=Image.Dither.NONE))
    pal[0].save(
        path,
        save_all=True,
        append_images=pal[1:],
        duration=70,
        loop=0,
        optimize=True,
        disposal=2,
    )


def plasma_color(v: int) -> tuple[int, int, int]:
    """v 约 -500..500，压成暗底上的亮斑，避免整屏糊成噪点。"""
    t = (v + 508) / 1016
    if t < 0:
        t = 0
    elif t > 1:
        t = 1
    stops = (
        (0.00, (2, 0, 12)),
        (0.28, (8, 0, 28)),
        (0.46, (70, 0, 90)),
        (0.58, (210, 30, 140)),
        (0.70, (255, 150, 60)),
        (0.80, (255, 244, 210)),
        (0.90, (40, 210, 255)),
        (1.00, (4, 16, 70)),
    )
    for i in range(len(stops) - 1):
        t0, c0 = stops[i]
        t1, c1 = stops[i + 1]
        if t <= t1:
            u = 0 if t1 == t0 else (t - t0) / (t1 - t0)
            return lerp(c0, c1, u)
    return stops[-1][1]


def render_plasma() -> list[Image.Image]:
    frames: list[Image.Image] = []
    for f in range(FRAMES):
        t = f * 4
        buf = blank()
        for y in range(H):
            row = y * W * 3
            yy = y * 3
            for x in range(W):
                v = sin256(x * 3 + t)
                v += sin256(yy + t * 2)
                v += sin256(x + y + t * 3)
                dx = x - CX
                dy = y - CY
                dist = int(math.hypot(dx, dy))
                v += sin256(dist * 2 - t)
                shade = 150 - dist
                if shade < 28:
                    shade = 28
                v = v * shade // 150
                r, g, b = q565(*plasma_color(v))
                i = row + x * 3
                buf[i] = r
                buf[i + 1] = g
                buf[i + 2] = b
        frames.append(to_image(buf))
    return frames


STARS = (
    (18, 16), (46, 28), (78, 12), (110, 22), (150, 10), (188, 18), (222, 26),
    (28, 48), (96, 40), (168, 36), (206, 52), (12, 70), (64, 64), (132, 58),
    (236, 74), (40, 88), (200, 84),
)


def render_aurora() -> list[Image.Image]:
    frames: list[Image.Image] = []
    for f in range(FRAMES):
        t = f * 4
        buf = blank()
        for x, y in STARS:
            bri = 90 + ((sin256(t * 3 + x * 5) + 127) * 140 // 254)
            if bri > 150:
                put(buf, x, y - 1, (bri // 3, bri // 3, bri // 2))
                put(buf, x - 1, y, (bri // 3, bri // 3, bri // 2))
                put(buf, x + 1, y, (bri // 3, bri // 3, bri // 2))
            put(buf, x, y, (bri, bri, min(255, bri + 30)))

        curtains = (
            (0, 2, (40, 255, 150), (20, 80, 40)),
            (80, 3, (180, 80, 255), (40, 10, 70)),
            (160, 5, (80, 220, 255), (10, 40, 60)),
        )
        for phase, freq, hot, dim in curtains:
            for x in range(W):
                sway = sin256(x * freq + t + phase)
                top = 28 + sway // 3
                thick = 78 + sin256(x * 2 + phase + t // 2) // 4
                bright = (sin256(x * 4 - t * 2 + phase) + 127) // 2
                for y in range(max(0, top), min(H - 36, top + thick)):
                    u = (y - top) / thick
                    edge = 1 - abs(u - 0.42) * 2.1
                    if edge < 0:
                        edge = 0
                    k = edge * (0.45 + bright / 255)
                    color = lerp(dim, hot, k)
                    color = (int(color[0] * k), int(color[1] * k), int(color[2] * k))
                    add(buf, x, y, color)
                    mirror = 214 - y
                    if 156 <= mirror < H:
                        add(buf, x, mirror, (color[0] // 4, color[1] // 4, color[2] // 4))
        hline(buf, 0, W - 1, 156, (18, 28, 36))
        frames.append(to_image(buf))
    return frames


def fill_poly(buf: bytearray, pts: list[tuple[int, int]], color: tuple[int, int, int]) -> None:
    ys = [p[1] for p in pts]
    y0, y1 = max(0, min(ys)), min(H - 1, max(ys))
    for y in range(y0, y1 + 1):
        xs: list[int] = []
        n = len(pts)
        for i in range(n):
            x_a, y_a = pts[i]
            x_b, y_b = pts[(i + 1) % n]
            if (y_a <= y < y_b) or (y_b <= y < y_a):
                if y_b != y_a:
                    xs.append(x_a + (y - y_a) * (x_b - x_a) // (y_b - y_a))
        xs.sort()
        for i in range(0, len(xs) - 1, 2):
            hline(buf, xs[i], xs[i + 1], y, color)


def render_sunset() -> list[Image.Image]:
    frames: list[Image.Image] = []
    horizon = 146
    sun_y = 128
    sun_r = 52
    for f in range(FRAMES):
        buf = blank()
        for y in range(horizon):
            t = y / horizon
            if t < 0.5:
                color = lerp((6, 0, 22), (92, 12, 86), t / 0.5)
            else:
                color = lerp((92, 12, 86), (255, 96, 36), (t - 0.5) / 0.5)
            step = (y // 3) * 3 / horizon
            if step < 0.5:
                color = lerp((6, 0, 22), (92, 12, 86), step / 0.5)
            else:
                color = lerp((92, 12, 86), (255, 96, 36), (step - 0.5) / 0.5)
            hline(buf, 0, W - 1, y, color)

        for y in range(sun_y - sun_r, horizon):
            dy = y - sun_y
            half = int(math.sqrt(max(0, sun_r * sun_r - dy * dy)))
            if y > sun_y - 6:
                band = (y - (sun_y - 6)) // 4
                if band % 2 == 1:
                    continue
            t = (dy + sun_r) / (2 * sun_r)
            color = lerp((255, 236, 170), (255, 64, 28), t)
            hline(buf, CX - half, CX + half, y, color)

        for x, y in ((24, 18), (70, 14), (176, 16), (214, 22), (40, 36), (196, 40)):
            put(buf, x, y, (255, 220, 180))

        fill_poly(buf, [(0, horizon), (38, 118), (78, horizon)], (16, 4, 32))
        fill_poly(buf, [(52, horizon), (112, 100), (168, horizon)], (12, 2, 28))
        fill_poly(buf, [(150, horizon), (196, 112), (239, horizon)], (18, 4, 36))
        hline(buf, 0, W - 1, horizon, (255, 80, 140))
        hline(buf, 0, W - 1, horizon + 1, (40, 10, 28))

        floor = horizon + 10
        for i in range(-7, 8):
            x1 = CX + i * 36
            fade = 1 - abs(i) / 9
            color = (
                int(255 * fade),
                int(48 * fade),
                int(160 * fade),
            ) if i % 2 == 0 else (
                int(48 * fade),
                int(210 * fade),
                int(255 * fade),
            )
            line(buf, CX, floor, x1, H - 1, color)

        scroll = f % 16
        for i in range(1, 12):
            z = i * 18 - scroll
            if z < 12:
                z += 14 * 12
            y = floor + (z * z) // 36
            if y >= H:
                continue
            near = (y - floor) / (H - floor)
            bri = int(50 + near * 190)
            color = (bri, bri // 6, int(bri * 0.75))
            hline(buf, 0, W - 1, y, color)
        frames.append(to_image(buf))
    return frames


def rot(x: float, y: float, deg: float) -> tuple[int, int]:
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    return int(CX + x * c - y * s), int(CY + x * s + y * c)


def render_kaleido() -> list[Image.Image]:
    frames: list[Image.Image] = []
    petals = (
        ((0, -28), (7, -78), (0, -92), (-7, -78), (255, 70, 170)),
        ((0, -44), (5, -108), (0, -122), (-5, -108), (70, 210, 255)),
    )
    gems = ((22, -62, (255, 196, 70)), (-16, -86, (255, 255, 255)))
    for f in range(FRAMES):
        buf = blank()
        spin = f * 360 / FRAMES
        back = -spin * 0.65
        pulse = 5 + (sin256(f * 8) + 127) // 36
        for ring, color in ((108, (40, 16, 70)), (78, (20, 40, 70)), (46, (50, 16, 40))):
            for deg in range(0, 360, 4):
                x, y = rot(0, -ring, deg)
                put(buf, x, y, color)
        disc(buf, CX, CY, pulse + 8, (36, 0, 48))
        disc(buf, CX, CY, pulse, (255, 190, 220))
        for k in range(12):
            mirror = 1 if k % 2 == 0 else -1
            base = k * 30 + spin
            for poly in petals:
                pts = [rot(x * mirror, y, base) for x, y in poly[:4]]
                fill_poly(buf, pts, poly[4])
            for gx, gy, color in gems:
                ox, oy = rot(gx * mirror, gy, base + back)
                disc(buf, ox, oy, 3, color)
        frames.append(to_image(buf))
    return frames


def main() -> None:
    OUT.mkdir(exist_ok=True)
    jobs = (
        ("cand_plasma.gif", render_plasma),
        ("cand_aurora.gif", render_aurora),
        ("cand_sunset.gif", render_sunset),
        ("cand_kaleido.gif", render_kaleido),
    )
    for name, render in jobs:
        path = OUT / name
        save_gif(render(), path)
        print(path)


if __name__ == "__main__":
    main()
