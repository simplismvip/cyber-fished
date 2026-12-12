#!/usr/bin/env python3
"""按固件 rose_scene / petal_scene 算法渲染预览 GIF。"""

from __future__ import annotations

import math
import struct
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
GEN = ROOT / "main" / "generated"
PREVIEW = ROOT / "preview"
DESKTOP = Path.home() / "Desktop"
W = H = 240


def rgb565(r: int, g: int, b: int) -> int:
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def unpack565(buf: bytes) -> Image.Image:
    img = Image.new("RGB", (W, H))
    px = img.load()
    for i, (lo, hi) in enumerate(zip(buf[0::2], buf[1::2])):
        v = lo | (hi << 8)
        r = ((v >> 11) & 31) * 255 // 31
        g = ((v >> 5) & 63) * 255 // 63
        b = (v & 31) * 255 // 31
        px[i % W, i // W] = (r, g, b)
    return img


def color_tuple(c: int) -> tuple[int, int, int]:
    r = ((c >> 11) & 31) * 255 // 31
    g = ((c >> 5) & 63) * 255 // 63
    b = (c & 31) * 255 // 31
    return r, g, b


def load_bg_dim() -> Image.Image:
    path = GEN / "bg_dim.rgb565"
    return unpack565(path.read_bytes())


def plot(px, x: int, y: int, color: tuple[int, int, int]) -> None:
    if 0 <= x < W and 0 <= y < H:
        px[x, y] = color


def line(px, x0: int, y0: int, x1: int, y1: int, color: tuple[int, int, int]) -> None:
    dx = abs(x1 - x0)
    sx = 1 if x0 < x1 else -1
    dy = -abs(y1 - y0)
    sy = 1 if y0 < y1 else -1
    err = dx + dy
    while True:
        plot(px, x0, y0, color)
        if x0 == x1 and y0 == y1:
            break
        e2 = err * 2
        if e2 >= dy:
            err += dy
            x0 += sx
        if e2 <= dx:
            err += dx
            y0 += sy


def render_rose(bg: Image.Image, frames: int = 40, dt: float = 0.05) -> list[Image.Image]:
    layers = [
        (1.00, color_tuple(rgb565(255, 214, 96))),
        (0.55, color_tuple(rgb565(255, 140, 170))),
    ]
    spin = 0.0
    out = []
    for _ in range(frames):
        spin += dt * 0.85
        if spin > math.tau:
            spin -= math.tau
        breath = 1.0 + 0.03 * math.sin(spin * 2.0)
        frame = bg.copy()
        px = frame.load()
        for scale, color in layers:
            radius = 98 * scale * breath
            prev = None
            for i in range(121):
                petal = i * math.tau / 120
                rad = abs(math.cos(4 * petal)) * radius
                ang = petal + spin
                x = 120 + int(rad * math.cos(ang))
                y = 120 + int(rad * math.sin(ang))
                if prev is not None:
                    line(px, prev[0], prev[1], x, y, color)
                prev = (x, y)
        out.append(frame.resize((W * 2, H * 2), Image.NEAREST))
    return out


class Petal:
    __slots__ = ("home", "y", "phase", "amp", "vy", "spin", "spin_v", "tint")

    def __init__(self) -> None:
        self.home = 0.0
        self.y = 0.0
        self.phase = 0.0
        self.amp = 0.0
        self.vy = 0.0
        self.spin = 0.0
        self.spin_v = 0.0
        self.tint = 0


def render_petal(bg: Image.Image, frames: int = 48, dt: float = 0.05) -> list[Image.Image]:
    pal = [
        color_tuple(rgb565(255, 170, 196)),
        color_tuple(rgb565(255, 228, 236)),
        color_tuple(rgb565(255, 206, 148)),
        color_tuple(rgb565(255, 132, 168)),
    ]
    hi = [
        color_tuple(rgb565(255, 212, 226)),
        color_tuple(rgb565(255, 242, 246)),
        color_tuple(rgb565(255, 230, 200)),
        color_tuple(rgb565(255, 194, 212)),
    ]
    k_ry = 11
    half88 = [0] * (k_ry * 2 + 1)
    inv_half2 = [0] * (k_ry * 2 + 1)
    for ly in range(-k_ry, k_ry + 1):
        along = (ly / k_ry + 1.0) * 0.5
        half = 2.2 + 3.4 * math.sin(along * math.pi)
        if half < 0.4:
            half = 0.4
        idx = ly + k_ry
        half88[idx] = int(half * 256.0 + 0.5)
        inv_half2[idx] = int(65536.0 / (half * half) + 0.5)

    rng = 0x5A0FEE

    def rnd() -> int:
        nonlocal rng
        rng ^= (rng << 13) & 0xFFFFFFFF
        rng ^= rng >> 17
        rng ^= (rng << 5) & 0xFFFFFFFF
        rng &= 0xFFFFFFFF
        return (rng >> 16) & 0xFF

    def reset(p: Petal, from_top: bool) -> None:
        p.home = float(16 + (rnd() % 208))
        p.y = float(-12 - (rnd() % 48)) if from_top else float(rnd() % 220)
        p.phase = (rnd() % 200) * 0.0314
        p.amp = float(10 + (rnd() % 16))
        p.vy = float(18 + (rnd() % 16))
        p.spin = (rnd() % 200) * 0.0314
        p.spin_v = (1.0 if (rnd() & 1) else -1.0) * (0.7 + (rnd() % 8) * 0.12)
        p.tint = rnd() % 4

    petals = [Petal() for _ in range(12)]
    for p in petals:
        reset(p, False)

    inv_ry2 = 65536 // (k_ry * k_ry)
    out = []
    for _ in range(frames):
        for p in petals:
            p.y += p.vy * dt
            p.phase += dt * 1.3
            p.spin += p.spin_v * dt
            if p.y > 252.0:
                reset(p, True)
        frame = bg.copy()
        px = frame.load()
        for p in petals:
            cx = p.home + math.sin(p.phase) * p.amp
            cy = p.y
            c = int(math.cos(p.spin) * 256.0)
            s = int(math.sin(p.spin) * 256.0)
            color = pal[p.tint]
            highlight = hi[p.tint]
            ix, iy = int(cx), int(cy)
            for ly in range(-k_ry, k_ry + 1):
                idx = ly + k_ry
                h88 = half88[idx]
                if h88 < 102:
                    continue
                ihalf = (h88 + 255) >> 8
                inv_h2 = inv_half2[idx]
                ly_term = (ly * ly) * inv_ry2
                for lx in range(-ihalf, ihalf + 1):
                    e = (lx * lx) * inv_h2 + ly_term
                    if e > 65536:
                        continue
                    dx = (lx * c - ly * s) >> 8
                    dy = (lx * s + ly * c) >> 8
                    use_hi = e < 18350 and ly > int(-0.3 * k_ry)
                    plot(px, ix + dx, iy + dy, highlight if use_hi else color)
        out.append(frame.resize((W * 2, H * 2), Image.NEAREST))
    return out


def save_gif(frames: list[Image.Image], path: Path, duration: int = 50) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    frames[0].save(
        path,
        save_all=True,
        append_images=frames[1:],
        duration=duration,
        loop=0,
        optimize=False,
    )
    print("wrote", path, "frames", len(frames), "bytes", path.stat().st_size)


def main() -> None:
    bg = load_bg_dim()
    rose = render_rose(bg)
    petal = render_petal(bg)
    for name, frames in (("rose.gif", rose), ("petal.gif", petal)):
        save_gif(frames, PREVIEW / name)
        save_gif(frames, DESKTOP / name)


if __name__ == "__main__":
    main()
