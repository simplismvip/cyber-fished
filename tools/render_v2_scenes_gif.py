#!/usr/bin/env python3
"""按固件夜雨场景的整数算法渲染 preview/rain.gif。"""

from __future__ import annotations

import array
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
GEN = ROOT / "main" / "generated"
PREVIEW = ROOT / "preview"
W = H = 240
FRAMES = 96

KSIN = (
    0, 12, 25, 37, 49, 60, 71, 81, 90, 98, 106, 112, 117, 122, 125, 126,
    127, 126, 125, 122, 117, 112, 106, 98, 90, 81, 71, 60, 49, 37, 25, 12,
    0, -12, -25, -37, -49, -60, -71, -81, -90, -98, -106, -112, -117, -122, -125, -126,
    -127, -126, -125, -122, -117, -112, -106, -98, -90, -81, -71, -60, -49, -37, -25, -12,
)


def cdiv(a: int, b: int) -> int:
    """C++ 整数除法：向 0 截断。"""
    if a < 0:
        return -((-a) // b)
    return a // b


def i16(v: int) -> int:
    return ((v + 32768) & 0xFFFF) - 32768


def sin256(phase: int) -> int:
    return KSIN[((phase % (1 << 32)) >> 2) & 63]


def cos256(phase: int) -> int:
    return sin256(phase + 64)


def rgb565(r: int, g: int, b: int) -> int:
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | ((b & 0xFF) >> 3)


class Rng:
    def __init__(self, seed: int) -> None:
        self.s = seed & 0xFFFFFFFF

    def u8(self) -> int:
        s = self.s
        s ^= (s << 13) & 0xFFFFFFFF
        s ^= s >> 17
        s ^= (s << 5) & 0xFFFFFFFF
        self.s = s & 0xFFFFFFFF
        return (self.s >> 16) & 0xFF

    def upto(self, n: int) -> int:
        if n <= 1:
            return 0
        return self.u8() % n


class Fb:
    def __init__(self, bg: array.array) -> None:
        self.bg = bg
        self.px = array.array("H", bg)

    def copy_bg(self) -> None:
        self.px[:] = self.bg

    def plot(self, x: int, y: int, color: int) -> None:
        if 0 <= x < W and 0 <= y < H:
            self.px[y * W + x] = color & 0xFFFF

    def blend(self, dst: int, src: int, a: int) -> int:
        if a >= 8:
            return src
        if a <= 0:
            return dst
        dr = (dst >> 11) & 31
        dg = (dst >> 5) & 63
        db = dst & 31
        sr = (src >> 11) & 31
        sg = (src >> 5) & 63
        sb = src & 31
        r = dr + (((sr - dr) * a) >> 3)
        g = dg + (((sg - dg) * a) >> 3)
        b = db + (((sb - db) * a) >> 3)
        return (r << 11) | (g << 5) | b

    def blend_plot(self, x: int, y: int, src: int, a: int) -> None:
        if not (0 <= x < W and 0 <= y < H):
            return
        i = y * W + x
        self.px[i] = self.blend(self.px[i], src, a)

    def isqrt(self, n: int) -> int:
        if n <= 0:
            return 0
        x = n
        y = (x + 1) // 2
        while y < x:
            x = y
            y = (x + n // x) // 2
        return x

    def fill_ell(self, cx: int, cy: int, rx: int, ry: int, color: int, blend: int) -> None:
        if rx <= 0 or ry <= 0:
            if blend > 0:
                self.blend_plot(cx, cy, color, blend)
            else:
                self.plot(cx, cy, color)
            return
        if cx + rx < 0 or cy + ry < 0 or cx - rx >= W or cy - ry >= H:
            return
        ry2 = ry * ry
        for dy in range(-ry, ry + 1):
            y = cy + dy
            if not (0 <= y < H):
                continue
            inner = ry2 - dy * dy
            span = self.isqrt(inner) * rx // ry
            x0 = cx - span
            x1 = cx + span
            if x0 < 0:
                x0 = 0
            if x1 >= W:
                x1 = W - 1
            row = y * W
            if blend > 0:
                for x in range(x0, x1 + 1):
                    i = row + x
                    self.px[i] = self.blend(self.px[i], color, blend)
            else:
                for x in range(x0, x1 + 1):
                    self.px[row + x] = color

    def circle(self, cx: int, cy: int, r: int, color: int) -> None:
        if r <= 0:
            self.plot(cx, cy, color)
            return
        x = 0
        y = r
        d = 3 - 2 * r
        while y >= x:
            self.plot(cx + x, cy + y, color)
            self.plot(cx - x, cy + y, color)
            self.plot(cx + x, cy - y, color)
            self.plot(cx - x, cy - y, color)
            self.plot(cx + y, cy + x, color)
            self.plot(cx - y, cy + x, color)
            self.plot(cx + y, cy - x, color)
            self.plot(cx - y, cy - x, color)
            x += 1
            if d > 0:
                y -= 1
                d += 4 * (x - y) + 10
            else:
                d += 4 * x + 6

    def flat_oval(self, cx: int, cy: int, rx: int, ry: int, color: int) -> None:
        if rx < 1:
            rx = 1
        if ry < 1:
            ry = 1
        rx2 = rx * rx
        for dx in range(-rx, rx + 1):
            dy = ry * self.isqrt(rx2 - dx * dx) // rx
            self.plot(cx + dx, cy - dy, color)
            if dy != 0:
                self.plot(cx + dx, cy + dy, color)

    def line(self, x0: int, y0: int, x1: int, y1: int, color: int) -> None:
        dx = x1 - x0 if x0 < x1 else x0 - x1
        dy = y0 - y1 if y0 < y1 else y1 - y0
        sx = 1 if x0 < x1 else -1
        sy = 1 if y0 < y1 else -1
        err = dx + dy
        for _ in range(512):
            self.plot(x0, y0, color)
            if x0 == x1 and y0 == y1:
                break
            e2 = err * 2
            if e2 >= dy:
                err += dy
                x0 += sx
            if e2 <= dx:
                err += dx
                y0 += sy

    def image(self) -> Image.Image:
        raw = bytearray(W * H * 3)
        o = 0
        for v in self.px:
            raw[o] = ((v >> 11) & 31) * 255 // 31
            raw[o + 1] = ((v >> 5) & 63) * 255 // 63
            raw[o + 2] = (v & 31) * 255 // 31
            o += 3
        img = Image.frombytes("RGB", (W, H), bytes(raw))
        return img.resize((W * 2, H * 2), Image.NEAREST)


def load_bg() -> array.array:
    raw = (GEN / "bg_dim.rgb565").read_bytes()
    return array.array("H", raw)


def run(fb: Fb, step_draw, frames: int = FRAMES) -> list[Image.Image]:
    out = []
    for _ in range(frames):
        fb.copy_bg()
        step_draw()
        out.append(fb.image())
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


def render_rain(fb: Fb) -> list[Image.Image]:
    rng = Rng(0xA11A01)
    drops = []

    def reset(drop: dict, from_top: bool) -> None:
        drop["mode"] = 0
        drop["age"] = 0
        drop["len"] = 8 + rng.upto(9)
        drop["spd"] = 96 + rng.upto(80)
        drop["x"] = i16(rng.upto(W) << 4)
        if from_top:
            drop["y"] = i16(-(rng.upto(80) << 4))
        else:
            drop["y"] = i16(rng.upto(H) << 4)

    for _ in range(40):
        drop = {}
        reset(drop, False)
        drops.append(drop)
    bx = [0] * 8
    by = [0] * 8
    bolt_n = 0
    bolt_life = 0
    bolt_wait = 50
    wind = 0
    wind_target = 1
    tick = 0
    span = W << 4

    def spawn_bolt() -> None:
        nonlocal bolt_n, bolt_life, bolt_wait
        x = 24 + rng.upto(190)
        y = 0
        bolt_n = 6 + rng.upto(3)
        for i in range(bolt_n):
            bx[i] = i16(x)
            by[i] = i16(y)
            x += rng.upto(48) - 24
            if x < 8:
                x = 8
            elif x > 232:
                x = 232
            y += 26 + rng.upto(16)
            if y > 228:
                y = 228
                bolt_n = i + 1
                break
        bolt_life = 3
        bolt_wait = 80 + rng.upto(70)

    def step_draw() -> None:
        nonlocal wind, wind_target, tick, bolt_life, bolt_wait
        tick = (tick + 1) & 0xFFFF
        if tick % 80 == 0:
            wind_target = rng.upto(7) - 3
        if tick % 4 == 0:
            if wind < wind_target:
                wind += 1
            elif wind > wind_target:
                wind -= 1
        for drop in drops:
            if drop["mode"] == 0:
                drop["y"] = i16(drop["y"] + drop["spd"])
                x = drop["x"] + wind * 3
                if x < 0:
                    x += span
                elif x >= span:
                    x -= span
                drop["x"] = i16(x)
                py = drop["y"] >> 4
                floor_y = 196 + ((drop["x"] >> 4) & 15)
                if py >= floor_y:
                    drop["mode"] = 1
                    drop["age"] = 0
                    drop["y"] = i16(floor_y << 4)
            else:
                drop["age"] = (drop["age"] + 1) & 0xFF
                if drop["age"] > 10:
                    reset(drop, True)
        if bolt_life > 0:
            bolt_life -= 1
        elif bolt_wait > 0:
            bolt_wait -= 1
        else:
            spawn_bolt()
        for drop in drops:
            x = drop["x"] >> 4
            y = drop["y"] >> 4
            if drop["mode"] == 0:
                length = drop["len"]
                for i in range(length):
                    px = x + cdiv(wind * i, 5)
                    py = y - i
                    t = 255 - cdiv(i * 180, length)
                    if t < 70:
                        t = 70
                    color = rgb565(cdiv(t * 2, 3), cdiv(t * 4, 5), t)
                    fb.plot(px, py, color)
                    if i < 2:
                        fb.plot(px + 1, py, color)
            else:
                bri = 210 - drop["age"] * 16
                if bri < 40:
                    bri = 40
                fb.flat_oval(x, y, 2 + drop["age"], 1 + drop["age"] // 2, rgb565(cdiv(bri * 3, 4), bri, 255))
        if bolt_life > 0 and bolt_n >= 2:
            hot = bolt_life > 1
            core = rgb565(245, 248, 255) if hot else rgb565(140, 160, 200)
            glow = rgb565(90, 130, 220) if hot else rgb565(40, 60, 110)
            for i in range(bolt_n - 1):
                fb.line(bx[i], by[i], bx[i + 1], by[i + 1], glow)
                fb.line(bx[i] + 1, by[i], bx[i + 1] + 1, by[i + 1], glow)
                fb.line(bx[i], by[i], bx[i + 1], by[i + 1], core)

    return run(fb, step_draw)


def main() -> None:
    bg = load_bg()
    fb = Fb(bg)
    save_gif(render_rain(fb), PREVIEW / "rain.gif")


if __name__ == "__main__":
    main()
