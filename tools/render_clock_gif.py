#!/usr/bin/env python3
"""按固件 clock_scene 渲染 preview/clock.gif。未对时时从 10:32 走演示时间。"""

from __future__ import annotations

import math
import struct
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
W = H = 240
CX = 120
CY = 128
FACE = 85
RING_IN = 75
RIM_OUT = 73
RIM_IN = 70
NUM_R = 53
TAU = 6.2831853
HALF_PI = 1.5707963
FRAMES = 40
SCALE = 3

STARS = ((22, 58, 0.2), (208, 52, 1.4), (16, 150, 2.2), (216, 142, 0.8), (176, 40, 2.8), (46, 36, 1.8))
WEEK = ("SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT")
DIGIT = (
    (0x7, 0x5, 0x5, 0x5, 0x7), (0x2, 0x6, 0x2, 0x2, 0x7), (0x7, 0x1, 0x7, 0x4, 0x7), (0x7, 0x1, 0x7, 0x1, 0x7),
    (0x5, 0x5, 0x7, 0x1, 0x1), (0x7, 0x4, 0x7, 0x1, 0x7), (0x7, 0x4, 0x7, 0x5, 0x7), (0x7, 0x1, 0x1, 0x2, 0x2),
    (0x7, 0x5, 0x7, 0x5, 0x7), (0x7, 0x5, 0x7, 0x1, 0x7),
)
LETTER = (
    (0x2, 0x5, 0x7, 0x5, 0x5), (0x6, 0x5, 0x5, 0x5, 0x6), (0x7, 0x4, 0x6, 0x4, 0x7), (0x7, 0x4, 0x6, 0x4, 0x4),
    (0x5, 0x5, 0x7, 0x5, 0x5), (0x7, 0x2, 0x2, 0x2, 0x7), (0x5, 0x7, 0x5, 0x5, 0x5), (0x6, 0x5, 0x5, 0x5, 0x3),
    (0x7, 0x5, 0x5, 0x5, 0x7), (0x7, 0x5, 0x6, 0x5, 0x5), (0x7, 0x4, 0x7, 0x1, 0x7), (0x7, 0x2, 0x2, 0x2, 0x2),
    (0x5, 0x5, 0x5, 0x5, 0x7), (0x5, 0x5, 0x5, 0x7, 0x7),
)
ALPHABET = "ADEFHIMNORSTUW"
SLASH = (0x1, 0x1, 0x2, 0x4, 0x4)


def f32(v: float) -> float:
    return struct.unpack("<f", struct.pack("<f", float(v)))[0]


def plot(buf: bytearray, x: int, y: int, color: tuple[int, int, int]) -> None:
    if 0 <= x < W and 0 <= y < H:
        i = (y * W + x) * 3
        buf[i] = color[0]
        buf[i + 1] = color[1]
        buf[i + 2] = color[2]


def disc(buf: bytearray, cx: int, cy: int, r: int, color: tuple[int, int, int]) -> None:
    r2 = r * r
    for y in range(-r, r + 1):
        for x in range(-r, r + 1):
            if x * x + y * y <= r2:
                plot(buf, cx + x, cy + y, color)


def capsule(buf: bytearray, turns: float, length: int, radius: int, color: tuple[int, int, int]) -> None:
    ang = -HALF_PI + turns * TAU
    cs = math.cos(ang)
    sn = math.sin(ang)
    for i in range(length + 1):
        disc(buf, CX + int(cs * i), CY + int(sn * i), radius, color)


def tiny_heart(buf: bytearray, ox: int, oy: int, color: tuple[int, int, int]) -> None:
    rows = (0x36, 0x7F, 0x7F, 0x3E, 0x1C, 0x08)
    for y, bits in enumerate(rows):
        for x in range(7):
            if bits & (0x40 >> x):
                plot(buf, ox - 3 + x, oy - 2 + y, color)


def spark(buf: bytearray, x: int, y: int, bri: int) -> None:
    color = (bri, bri, bri * 15 // 16)
    for dx, dy in ((0, 0), (-1, 0), (1, 0), (0, -1), (0, 1), (-2, 0), (2, 0), (0, -2), (0, 2)):
        plot(buf, x + dx, y + dy, color)


def draw_digit(buf: bytearray, x: int, y: int, digit: int, color: tuple[int, int, int]) -> None:
    for row in range(5):
        for col in range(3):
            if (DIGIT[digit][row] & (0x4 >> col)) == 0:
                continue
            plot(buf, x + col * 2, y + row * 2, color)
            plot(buf, x + col * 2 + 1, y + row * 2, color)
            plot(buf, x + col * 2, y + row * 2 + 1, color)
            plot(buf, x + col * 2 + 1, y + row * 2 + 1, color)


def draw_tiny(buf: bytearray, x: int, y: int, rows: tuple[int, ...], color: tuple[int, int, int]) -> None:
    for row in range(5):
        for col in range(3):
            if rows[row] & (0x4 >> col):
                plot(buf, x + col, y + row, color)


def draw_tiny_text(buf: bytearray, x: int, y: int, text: str, color: tuple[int, int, int]) -> None:
    for ch in text:
        if "0" <= ch <= "9":
            draw_tiny(buf, x, y, DIGIT[ord(ch) - 48], color)
        elif ch == "/":
            draw_tiny(buf, x, y, SLASH, color)
        else:
            index = ALPHABET.find(ch)
            if index >= 0:
                draw_tiny(buf, x, y, LETTER[index], color)
        x += 4


def draw_hours(buf: bytearray) -> None:
    color = (255, 244, 230)
    for i in range(12):
        ang = -HALF_PI + i * TAU / 12.0
        x = CX + int(math.cos(ang) * NUM_R)
        y = CY + int(math.sin(ang) * NUM_R)
        hour = 12 if i == 0 else i
        if hour >= 10:
            draw_digit(buf, x - 7, y - 5, hour // 10, color)
            draw_digit(buf, x + 1, y - 5, hour % 10, color)
        else:
            draw_digit(buf, x - 3, y - 5, hour, color)


def frame(tick: float, demo: float) -> Image.Image:
    buf = bytearray(W * H * 3)
    for x, y, phase in STARS:
        wave = 0.5 + 0.5 * math.sin(tick * 2.4 + phase)
        spark(buf, x, y, int(90 + wave * 165))
    tiny_heart(buf, 24, 196, (255, 150, 180))
    tiny_heart(buf, 210, 188, (255, 150, 180))
    ring = (255, 214, 170)
    rim = (255, 150, 180)
    for y in range(-FACE, FACE + 1):
        for x in range(-FACE, FACE + 1):
            d2 = x * x + y * y
            if RING_IN * RING_IN <= d2 <= FACE * FACE:
                plot(buf, CX + x, CY + y, ring)
            elif RIM_IN * RIM_IN <= d2 <= RIM_OUT * RIM_OUT:
                plot(buf, CX + x, CY + y, rim)
    draw_hours(buf)
    second = math.fmod(demo, 60.0)
    minute = math.fmod(demo / 60.0, 60.0)
    hour = math.fmod(demo / 3600.0, 12.0)
    capsule(buf, hour / 12.0, 38, 6, (255, 236, 214))
    capsule(buf, minute / 60.0, 50, 5, (255, 176, 198))
    sec_ang = -HALF_PI + second / 60.0 * TAU
    capsule(buf, second / 60.0, 66, 2, (255, 96, 132))
    tiny_heart(buf, CX + int(math.cos(sec_ang) * 66.0), CY + int(math.sin(sec_ang) * 66.0), (255, 96, 132))
    disc(buf, CX, CY, 9, (255, 244, 230))
    disc(buf, CX, CY, 5, (255, 128, 164))
    draw_tiny_text(buf, CX - 6, CY - 42, "FRI", (255, 220, 206))
    draw_tiny_text(buf, CX + 22, CY - 2, "12/11", (255, 220, 206))
    img = Image.frombytes("RGB", (W, H), bytes(buf))
    return img.resize((W * SCALE, H * SCALE), Image.NEAREST)


def main() -> None:
    demo = f32(10 * 3600 + 32 * 60)
    tick = f32(0)
    step = f32(0.05)
    frames = []
    for _ in range(FRAMES):
        tick = f32(tick + step)
        demo = f32(demo + step)
        frames.append(frame(tick, demo))
    out = ROOT / "preview"
    base = frames[20].quantize(colors=32, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    pal = [frames[0].quantize(palette=base, dither=Image.Dither.NONE)]
    pal.extend(shot.quantize(palette=base, dither=Image.Dither.NONE) for shot in frames[1:])
    pal[0].save(out / "clock.gif", save_all=True, append_images=pal[1:], duration=50, loop=0, optimize=True, disposal=2)
    frames[20].save(out / "clock.png")
    print(out / "clock.gif")
    print(out / "clock.png")


if __name__ == "__main__":
    main()
