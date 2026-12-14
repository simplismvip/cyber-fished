#!/usr/bin/env python3
"""按固件 count_scene 的单精度时间和墨迹居中，重渲年份、生日预览。"""

from __future__ import annotations

import math
import struct
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
W = H = 240
SCALE = 3
FRAMES = 122
DT = 0.1
NUM_Y = 120
POOL = 176
RING = 24
PERIOD = 14.5

RING_X = (64, 62, 55, 45, 32, 17, 0, -17, -32, -45, -55, -62, -64, -62, -55, -45, -32, -17, 0, 17, 32, 45, 55, 62)
RING_Y = (0, 17, 32, 45, 55, 62, 64, 62, 55, 45, 32, 17, 0, -17, -32, -45, -55, -62, -64, -62, -55, -45, -32, -17)
YEAR = ((255, 210, 72), (255, 250, 232), (110, 216, 255), (255, 72, 96), (255, 150, 48))
BIRTH = ((255, 126, 176), (255, 214, 96), (255, 246, 232), (255, 78, 132), (255, 176, 206))


def f32(v: float) -> float:
    return struct.unpack("<f", struct.pack("<f", float(v)))[0]


def i16(v: int) -> int:
    v &= 0xFFFF
    return v - 0x10000 if v >= 0x8000 else v


def load_glyphs() -> dict[tuple[int, int], tuple[int, int, int, bytes]]:
    blob = (ROOT / "main/generated/font.bin").read_bytes()
    count = struct.unpack_from("<H", blob, 4)[0]
    glyphs = {}
    for i in range(count):
        cp, size, w, h, adv, blen, off = struct.unpack_from("<HBBBBHI", blob, 8 + i * 12)
        glyphs[(cp, size)] = (w, h, adv, blob[off : off + blen])
    return glyphs


GLYPHS = load_glyphs()


def draw_pop(buf: bytearray, text: str, size: int, cx: int, cy: int, color: tuple[int, int, int], scale: int, spread: int) -> None:
    box_w = 0
    ink_top, ink_bot = 255, 0
    parts = []
    for ch in text:
        g = GLYPHS.get((ord(ch), size))
        if g is None:
            continue
        w, h, adv, bits = g
        box_w += adv
        stride = (w + 7) // 8
        top, bot = h, 0
        for row in range(h):
            if any(bits[row * stride : (row + 1) * stride]):
                top = min(top, row)
                bot = row + 1
        if bot > top:
            ink_top = min(ink_top, top)
            ink_bot = max(ink_bot, bot)
        parts.append((w, h, adv, bits, stride))
    if not parts or ink_bot <= ink_top:
        return
    dw = box_w * scale // 256
    origin_x = cx - dw // 2
    origin_y = cy - (ink_top + ink_bot) * scale // 512
    x = 0
    r, g, b = color
    for w, h, adv, bits, stride in parts:
        for row in range(h):
            y0 = origin_y + row * scale // 256 - spread
            y1 = origin_y + (row + 1) * scale // 256 + spread
            if y1 <= y0:
                y1 = y0 + 1
            for col in range(w):
                if (bits[row * stride + (col >> 3)] & (0x80 >> (col & 7))) == 0:
                    continue
                x0 = origin_x + (x + col) * scale // 256 - spread
                x1 = origin_x + (x + col + 1) * scale // 256 + spread
                if x1 <= x0:
                    x1 = x0 + 1
                for yy in range(max(0, y0), min(H, y1)):
                    row_i = yy * W * 3
                    for xx in range(max(0, x0), min(W, x1)):
                        i = row_i + xx * 3
                        buf[i] = r
                        buf[i + 1] = g
                        buf[i + 2] = b
        x += adv


def pop_scale(u: float, rest: int, punch: int) -> int:
    if u < f32(0.12):
        return rest + punch - int(f32(punch) * f32(0.12) * (u / f32(0.12)))
    if u < f32(0.30):
        t = (u - f32(0.12)) / f32(0.18)
        return rest + int(f32(punch) * (f32(0.88) * (f32(1) - t * t) - f32(0.18) * t))
    if u < f32(0.46):
        t = (u - f32(0.30)) / f32(0.16)
        return rest - punch // 6 + int((f32(punch) / f32(6)) * t)
    return rest


def hop(u: float) -> float:
    if u >= f32(0.42):
        return f32(0)
    return f32(f32(-15) * math.sin(f32(u / f32(0.42) * f32(3.1415926))))


class Scene:
    def __init__(self, birth: bool) -> None:
        self.birth = birth
        self.palette = BIRTH if birth else YEAR
        self.rng = 0xC0FFEE
        self.time = f32(0)
        self.mark = -1
        self.sparks = [[0, 0, 0, 0, 0, 0] for _ in range(POOL)]

    def rnd(self) -> int:
        s = self.rng
        s = (s ^ ((s << 13) & 0xFFFFFFFF)) & 0xFFFFFFFF
        s = (s ^ (s >> 17)) & 0xFFFFFFFF
        s = (s ^ ((s << 5) & 0xFFFFFFFF)) & 0xFFFFFFFF
        self.rng = s
        return (s >> 16) & 0xFF

    def find_free(self) -> int:
        oldest = 0
        for i, spark in enumerate(self.sparks):
            if spark[4] == 0:
                return i
            if spark[4] < self.sparks[oldest][4]:
                oldest = i
        return oldest

    def spawn(self, x: int, y: int, ang: int, speed: int, tint: int, life: int) -> None:
        spark = self.sparks[self.find_free()]
        spark[0] = i16(x << 4)
        spark[1] = i16(y << 4)
        spark[2] = i16(RING_X[ang] * speed // 64)
        spark[3] = i16(RING_Y[ang] * speed // 64)
        spark[4] = life & 0xFF
        spark[5] = tint % 5

    def burst(self, x: int, y: int, tint: int, count: int, speed: int) -> None:
        for i in range(count):
            ang = (i * RING // count + (self.rnd() & 1)) % RING
            sp = speed + self.rnd() % 21 - 8
            self.spawn(x, y, ang, sp, (tint + (i & 3)) % 5, 20 + self.rnd() % 8)
        for i in range(count // 2):
            self.spawn(x, y, (i * 2) % RING, speed // 2 + 8, 1, 12)

    def boom(self, cx: int, cy: int) -> None:
        self.burst(cx, cy, 1, 28, 200)
        self.burst(cx - 62, cy - 36, 0, 16, 156)
        self.burst(cx + 62, cy - 28, 3, 16, 156)
        self.burst(cx, cy - 58, 4 if self.birth else 2, 14, 140)

    def step(self) -> None:
        for spark in self.sparks:
            if spark[4] == 0:
                continue
            spark[0] = i16(spark[0] + spark[2])
            spark[1] = i16(spark[1] + spark[3])
            spark[2] = i16((spark[2] * 30) >> 5)
            spark[3] = i16((spark[3] * 30) >> 5)
            spark[3] = i16(spark[3] + 7)
            spark[4] = (spark[4] - 1) & 0xFF
            if spark[1] > (250 << 4) or spark[0] < (-16 << 4) or spark[0] > (256 << 4):
                spark[4] = 0

    def shade(self, tint: int, scale: int) -> tuple[int, int, int]:
        if scale < 0:
            scale = 0
        elif scale > 255:
            scale = 255
        pal = self.palette[tint]
        return (pal[0] * scale // 255, pal[1] * scale // 255, pal[2] * scale // 255)

    def plot(self, buf: bytearray, x: int, y: int, color: tuple[int, int, int]) -> None:
        if 0 <= x < W and 0 <= y < H:
            i = (y * W + x) * 3
            buf[i] = color[0]
            buf[i + 1] = color[1]
            buf[i + 2] = color[2]

    def draw_sparks(self, buf: bytearray) -> None:
        for spark in self.sparks:
            if spark[4] == 0:
                continue
            bri = 255 if spark[4] * 14 > 255 else spark[4] * 14
            for i in range(4):
                scale = bri - i * 48
                if scale < 36:
                    continue
                x = (spark[0] - spark[2] * i) >> 4
                y = (spark[1] - spark[3] * i) >> 4
                color = self.shade(spark[5], scale)
                self.plot(buf, x, y, color)
                if i == 0:
                    dim = self.shade(spark[5], scale // 2)
                    self.plot(buf, x + 1, y, color)
                    self.plot(buf, x, y + 1, color)
                    self.plot(buf, x - 1, y, dim)
                    self.plot(buf, x, y - 1, dim)

    def frame(self, entered: bool) -> Image.Image:
        if entered:
            self.time = f32(0)
            self.mark = -1
            for spark in self.sparks:
                spark[:] = [0, 0, 0, 0, 0, 0]
        self.time = f32(self.time + f32(DT))
        cycle = math.fmod(self.time, f32(PERIOD))
        finale = bool(cycle >= f32(10))
        tick = 10 if finale else int(cycle / f32(1))
        local = cycle - f32(10) if finale else cycle - f32(tick)
        phase = 100 + int(local / f32(0.32)) if finale else tick
        if phase != self.mark:
            self.mark = phase
            if not finale:
                self.boom(W // 2, NUM_Y)
            elif phase == 100:
                self.boom(W // 2, NUM_Y)
                self.burst(40, 40, 0, 16, 170)
                self.burst(200, 46, 3, 16, 170)
                self.burst(36, 176, 2, 14, 150)
                self.burst(204, 170, 4, 14, 150)
            else:
                x = 24 + self.rnd() % 192
                lower = (self.rnd() & 1) != 0
                y = 150 + self.rnd() % 64 if lower else 18 + self.rnd() % 72
                self.burst(x, y, self.rnd() % 5, 16, 160)
                x2 = 24 + self.rnd() % 192
                y2 = 150 + self.rnd() % 64 if (self.rnd() & 1) != 0 else 18 + self.rnd() % 72
                self.burst(x2, y2, self.rnd() % 5, 12, 140)
        self.step()
        buf = bytearray(W * H * 3)
        self.draw_sparks(buf)
        if not finale:
            text = str(10 - tick)
            glow = (255, 96, 150) if self.birth else (255, 176, 48)
            ink = (255, 236, 244) if self.birth else (255, 246, 220)
            scale = pop_scale(local, 500, 150)
            y = NUM_Y + int(hop(local))
            face = (255, 255, 255) if local < f32(0.08) else ink
            draw_pop(buf, text, 2, W // 2, y, glow, scale, 4)
            draw_pop(buf, text, 2, W // 2, y, face, scale, 2)
        else:
            glow = (255, 110, 164) if self.birth else (255, 186, 64)
            ink = (255, 228, 238) if self.birth else (255, 244, 210)
            scale = pop_scale(local, 256, 24)
            y = NUM_Y + int(hop(local))
            words = "生日快乐" if self.birth else "新年快乐"
            face = (255, 255, 255) if local < f32(0.08) else ink
            draw_pop(buf, words, 3, W // 2, y, glow, scale, 2)
            draw_pop(buf, words, 3, W // 2, y, face, scale, 1)
        return Image.frombytes("RGB", (W, H), bytes(buf)).resize((W * SCALE, H * SCALE), Image.NEAREST)


def save_gif(frames: list[Image.Image], path: Path) -> None:
    sheet = Image.new("RGB", (W * SCALE, H * SCALE * 3))
    for i, idx in enumerate((0, FRAMES // 2, FRAMES - 1)):
        sheet.paste(frames[idx], (0, i * H * SCALE))
    base = sheet.quantize(colors=96, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    pal = [frames[0].quantize(palette=base, dither=Image.Dither.NONE)]
    pal.extend(frame.quantize(palette=base, dither=Image.Dither.NONE) for frame in frames[1:])
    pal[0].save(path, save_all=True, append_images=pal[1:], duration=100, loop=0, optimize=True, disposal=2)


def render(birth: bool) -> tuple[list[Image.Image], Image.Image]:
    scene = Scene(birth)
    frames = [scene.frame(i == 0) for i in range(FRAMES)]
    return frames, frames[4]


def main() -> None:
    out = ROOT / "preview"
    year, year_still = render(False)
    birth, birth_still = render(True)
    save_gif(year, out / "count.gif")
    save_gif(birth, out / "birth.gif")
    year_still.save(out / "count.png")
    birth_still.save(out / "birth.png")
    print(out / "count.gif")
    print(out / "birth.gif")


if __name__ == "__main__":
    main()
