#!/usr/bin/env python3
"""候选效果预览：穿梭隧道、合成器地平线、激光。先出 GIF，不进固件。"""

from __future__ import annotations

import math
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
PREVIEW = ROOT / "preview"
W = H = 240
FRAMES = 96


def save_gif(frames: list[Image.Image], path: Path) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    frames[0].save(
        path,
        save_all=True,
        append_images=frames[1:],
        duration=50,
        loop=0,
        optimize=False,
    )
    print("wrote", path, "frames", len(frames), "bytes", path.stat().st_size)


class Canvas:
    def __init__(self) -> None:
        self.buf = bytearray(W * H * 3)

    def clear(self) -> None:
        self.buf[:] = b"\x00" * (W * H * 3)

    def plot(self, x: int, y: int, r: int, g: int, b: int) -> None:
        if 0 <= x < W and 0 <= y < H:
            i = (y * W + x) * 3
            self.buf[i] = r
            self.buf[i + 1] = g
            self.buf[i + 2] = b

    def add(self, x: int, y: int, r: int, g: int, b: int) -> None:
        if not (0 <= x < W and 0 <= y < H):
            return
        i = (y * W + x) * 3
        self.buf[i] = min(255, self.buf[i] + r)
        self.buf[i + 1] = min(255, self.buf[i + 1] + g)
        self.buf[i + 2] = min(255, self.buf[i + 2] + b)

    def fill_row(self, y: int, r: int, g: int, b: int) -> None:
        if not (0 <= y < H):
            return
        row = bytes((r, g, b)) * W
        start = y * W * 3
        self.buf[start : start + W * 3] = row

    def image(self) -> Image.Image:
        img = Image.frombytes("RGB", (W, H), bytes(self.buf))
        return img.resize((W * 2, H * 2), Image.NEAREST)


def shade(base: tuple[int, int, int], k: int) -> tuple[int, int, int]:
    return (min(255, base[0] * k // 255), min(255, base[1] * k // 255), min(255, base[2] * k // 255))


def line_add(cv: Canvas, x0: float, y0: float, x1: float, y1: float, color: tuple[int, int, int], width: int) -> None:
    dx = x1 - x0
    dy = y1 - y0
    length = math.hypot(dx, dy)
    if length < 1:
        return
    steps = int(length)
    px = -dy / length
    py = dx / length
    for i in range(steps + 1):
        t = i / steps
        x = x0 + dx * t
        y = y0 + dy * t
        for w in range(-width, width + 1):
            fall = 255 - abs(w) * 220 // (width + 1)
            if fall < 20:
                continue
            cv.add(int(x + px * w), int(y + py * w), color[0] * fall // 255, color[1] * fall // 255, color[2] * fall // 255)


def render_warp() -> list[Image.Image]:
    cv = Canvas()
    focal = 22.0
    streaks = []
    for i in range(150):
        ang = (i * 2.399) % math.tau
        z = 0.16 + (i % 50) / 50 * 0.9
        hue = i % 5
        streaks.append([ang, z, hue])
    rings = [0.55 + i * 0.62 for i in range(8)]
    out = []
    for _ in range(FRAMES):
        cv.clear()
        for i, z in enumerate(rings):
            z -= 0.018
            if z < 0.22:
                z += 4.8
            rings[i] = z
            half = focal / z
            if half < 8 or half > 200:
                continue
            bri = int(40 + min(half, 140) * 0.7)
            col = (bri // 3, bri // 2, bri)
            x0, y0 = 120 - half, 120 - half
            x1, y1 = 120 + half, 120 + half
            line_add(cv, x0, y0, x1, y0, col, 0)
            line_add(cv, x1, y0, x1, y1, col, 0)
            line_add(cv, x1, y1, x0, y1, col, 0)
            line_add(cv, x0, y1, x0, y0, col, 0)
        for s in streaks:
            s[1] -= 0.016
            if s[1] < 0.11:
                s[1] += 0.95
            z = s[1]
            ang = s[0]
            r0 = focal / z
            r1 = focal / (z + 0.055 + (0.12 if z < 0.35 else 0.0))
            if r1 < 6:
                r1 = 6
            c = math.cos(ang)
            sn = math.sin(ang)
            x0, y0 = 120 + c * r0, 120 + sn * r0
            x1, y1 = 120 + c * r1, 120 + sn * r1
            near = max(0, min(255, int(280 - z * 240)))
            if s[2] == 0:
                col = (near, near, 255)
            elif s[2] == 1:
                col = (near, int(near * 0.85), 255)
            elif s[2] == 2:
                col = (255, int(near * 0.7), near)
            else:
                col = (int(near * 0.75), int(near * 0.9), 255)
            line_add(cv, x0, y0, x1, y1, col, 1 if z < 0.28 else 0)
            if z < 0.22:
                cv.add(int(x0), int(y0), 255, 255, 255)
        out.append(cv.image())
    return out


def render_grid() -> list[Image.Image]:
    cv = Canvas()
    horizon = 118
    cx = 120
    out = []
    scroll = 0.0
    sway = 0.0
    for frame in range(FRAMES):
        cv.clear()
        for y in range(horizon):
            t = y / horizon
            r = int(8 + 70 * t * t)
            g = int(2 + 8 * t)
            b = int(28 + 55 * t)
            cv.fill_row(y, r, g, b)
        for y in range(horizon, H):
            cv.fill_row(y, 8, 0, 18)
        sun_r = 46
        sun_y = 96
        for dy in range(-sun_r, sun_r + 1):
            yy = sun_y + dy
            if not (0 <= yy < horizon):
                continue
            span = int(math.sqrt(sun_r * sun_r - dy * dy))
            hot = (dy + sun_r) / (sun_r * 2)
            cr = 255
            cg = int(210 - hot * 90)
            cb = int(90 - hot * 70)
            cut = False
            if dy > -6:
                band = 5 + max(dy, 0) // 5
                if band < 3:
                    band = 3
                cut = (dy % band) < band // 2
            if cut:
                continue
            for dx in range(-span, span + 1):
                edge = (dx * dx + dy * dy) / (sun_r * sun_r)
                fade = 255 if edge < 0.55 else int(255 - (edge - 0.55) * 400)
                if fade < 0:
                    fade = 0
                cv.plot(cx + dx, yy, cr * fade // 255, cg * fade // 255, max(0, cb) * fade // 255)
        for gy in range(horizon - 10, horizon + 8):
            if not (0 <= gy < H):
                continue
            glow = 180 - abs(gy - horizon) * 16
            if glow < 0:
                continue
            for x in range(W):
                d = abs(x - cx)
                k = glow * (255 - min(d, 180)) // 255
                cv.add(x, gy, k, k // 5, k // 2)
        scroll = (scroll + 0.045) % 8.0
        sway = math.sin(frame * 0.07) * 18
        for i in range(16):
            z = (i * 0.5 + scroll) % 8.0
            if z < 0.55:
                continue
            y = horizon + int(78 / z)
            if y <= horizon or y >= H:
                continue
            bri = int(70 + min(y - horizon, 100) * 1.6)
            col = (min(255, bri), bri // 5, min(255, bri + 20))
            bend = sway * (y - horizon) / 120
            line_add(cv, bend, y, W - 1 + bend, y, col, 1 if y > 190 else 0)
        for lane in range(-8, 9):
            if lane == 0:
                continue
            x_far = cx + sway * 0.15
            x_near = cx + lane * 16 + sway
            bri = 180 if abs(lane) < 3 else 110
            line_add(cv, x_far, horizon + 2, x_near, H - 1, (bri, bri // 6, bri + 30), 0)
        out.append(cv.image())
    return out


def ray_end(x: float, y: float, dx: float, dy: float) -> tuple[float, float]:
    best = 1e9
    if dx > 1e-4:
        best = min(best, (W - 2 - x) / dx)
    elif dx < -1e-4:
        best = min(best, (1 - x) / dx)
    if dy > 1e-4:
        best = min(best, (H - 2 - y) / dy)
    elif dy < -1e-4:
        best = min(best, (1 - y) / dy)
    if best > 1e8:
        best = 20
    return x + dx * best, y + dy * best


def render_laser() -> list[Image.Image]:
    cv = Canvas()
    origin = (120.0, 214.0)
    beams = (
        (0.0, 0.95, 0.055, (80, 255, 255)),
        (2.1, 0.85, 0.037, (255, 60, 180)),
        (4.2, 0.55, 0.08, (140, 255, 90)),
    )
    hist: list[list[tuple[float, float]]] = [[], [], []]
    out = []
    for frame in range(FRAMES):
        cv.clear()
        cv.add(120, 214, 255, 255, 255)
        for r in range(1, 8):
            k = 180 // r
            for a in range(12):
                ang = a / 12 * math.tau
                cv.add(int(120 + math.cos(ang) * r), int(214 + math.sin(ang) * r * 0.6), k, k // 2, k)
        for bi, (phase, amp, speed, col) in enumerate(beams):
            ang = math.sin(frame * speed + phase) * amp - math.pi / 2
            dx, dy = math.cos(ang), math.sin(ang)
            x1, y1 = ray_end(origin[0], origin[1], dx, dy)
            hist[bi].append((x1, y1))
            if len(hist[bi]) > 5:
                hist[bi].pop(0)
            for age, (hx, hy) in enumerate(hist[bi]):
                fade = 50 + age * 40
                dim = (col[0] * fade // 255, col[1] * fade // 255, col[2] * fade // 255)
                line_add(cv, origin[0], origin[1], hx, hy, dim, 3)
            line_add(cv, origin[0], origin[1], x1, y1, (255, 255, 255), 1)
            line_add(cv, origin[0], origin[1], x1, y1, col, 4)
            spark = 6 + (frame + bi) % 3
            for k in range(spark):
                sa = ang + (k - spark / 2) * 0.18
                length = 8 + ((frame * 3 + k * 5) % 10)
                line_add(
                    cv,
                    x1,
                    y1,
                    x1 + math.cos(sa) * length,
                    y1 + math.sin(sa) * length,
                    col,
                    0,
                )
            cv.add(int(x1), int(y1), 255, 255, 255)
        out.append(cv.image())
    return out


def main() -> None:
    save_gif(render_warp(), PREVIEW / "warp.gif")
    save_gif(render_grid(), PREVIEW / "grid.gif")
    save_gif(render_laser(), PREVIEW / "laser.gif")


if __name__ == "__main__":
    main()
