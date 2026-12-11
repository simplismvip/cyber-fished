#!/usr/bin/env python3
"""用固件里的同一套贴图，把 240x240 两屏画成可查看的 PNG。"""

import math
import struct
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
GEN = ROOT / "main" / "generated"
OUT = ROOT / "preview"
W = H = 240


def unpack565(buf):
    img = Image.new("RGBA", (W, H))
    px = img.load()
    for i, (lo, hi) in enumerate(zip(buf[0::2], buf[1::2])):
        v = lo | (hi << 8)
        r = ((v >> 11) & 31) * 255 // 31
        g = ((v >> 5) & 63) * 255 // 63
        b = (v & 31) * 255 // 31
        px[i % W, i // W] = (r, g, b, 255)
    return img


def load_sprites(blob):
    assert blob[:4] == b"FSP1"
    count = struct.unpack_from("<H", blob, 4)[0]
    sprites = {}
    for i in range(count):
        sid, w, h, _, rgb_off, a_off = struct.unpack_from("<HHHHII", blob, 8 + i * 16)
        rgb = blob[rgb_off : rgb_off + w * h * 2]
        alpha = blob[a_off : a_off + w * h]
        im = Image.new("RGBA", (w, h))
        pix = im.load()
        for n in range(w * h):
            lo, hi = rgb[n * 2], rgb[n * 2 + 1]
            v = lo | (hi << 8)
            r = ((v >> 11) & 31) * 255 // 31
            g = ((v >> 5) & 63) * 255 // 63
            b = (v & 31) * 255 // 31
            pix[n % w, n // w] = (r, g, b, alpha[n])
        sprites[sid] = im
    return sprites


def load_font(blob):
    assert blob[:4] == b"FNT1"
    count = struct.unpack_from("<H", blob, 4)[0]
    glyphs = {}
    for i in range(count):
        e = 8 + i * 12
        cp, size, w, h, advance, nbytes, off = struct.unpack_from("<HBBBBHI", blob, e)
        glyphs[(cp, size)] = (w, h, advance, blob[off : off + nbytes])
    return glyphs


def blit_sway(dst, src, x, y, phase, amp):
    """根在底部，叶尖按二次曲线摆动，和固件 blit_shear 一致。"""
    w, h = src.size
    frame = Image.new("RGBA", (w + amp * 2 + 2, h), (0, 0, 0, 0))
    sp = src.load()
    fp = frame.load()
    denom = max(h - 1, 1)
    for sy in range(h):
        from_root = denom - sy
        bend = (from_root * from_root * 256) // (denom * denom)
        ang = (int(phase) - (from_root * 36) // denom) & 255
        shift = int(math.sin(ang * math.pi / 128) * amp * bend / 256)
        for sx in range(w):
            c = sp[sx, sy]
            if c[3] < 8:
                continue
            xx = sx + amp + 1 + shift
            if 0 <= xx < frame.size[0]:
                fp[xx, sy] = c
    dst.alpha_composite(frame, (x - amp - 1, y))


def blit(dst, src, x, y, flip=False):
    if flip:
        src = src.transpose(Image.FLIP_LEFT_RIGHT)
    dst.alpha_composite(src, (x, y))


def blit_fish(dst, src, x, y, flip=False, phase=40, tail_amp=3):
    if flip:
        src = src.transpose(Image.FLIP_LEFT_RIGHT)
    w, h = src.size
    frame = Image.new("RGBA", (w, h + tail_amp * 2), (0, 0, 0, 0))
    sp = src.load()
    fp = frame.load()
    for sx in range(w):
        sample_x = w - 1 - sx if flip else sx
        tail = sample_x - w * 2 // 3
        shift = 0
        span = max(w // 3, 1)
        if tail > 0 and tail_amp:
            shift = int(math.sin((phase + sample_x * 5) * math.pi / 128) * tail_amp * tail / span)
        for sy in range(h):
            c = sp[sx, sy]
            if c[3] < 8:
                continue
            yy = sy + tail_amp + shift
            if 0 <= yy < frame.size[1]:
                fp[sx, yy] = c
    dst.alpha_composite(frame, (x, y - tail_amp))


def ellipse(dst, cx, cy, rx, ry, color, alpha):
    px = dst.load()
    rr = rx * rx * ry * ry
    for y in range(-ry, ry + 1):
        yy = cy + y
        if yy < 0 or yy >= H:
            continue
        for x in range(-rx, rx + 1):
            if x * x * ry * ry + y * y * rx * rx > rr:
                continue
            xx = cx + x
            if xx < 0 or xx >= W:
                continue
            dr, dg, db, da = px[xx, yy]
            wgt = alpha / 255
            px[xx, yy] = (
                int(color[0] * wgt + dr * (1 - wgt)),
                int(color[1] * wgt + dg * (1 - wgt)),
                int(color[2] * wgt + db * (1 - wgt)),
                255,
            )


def measure(font, text, size):
    width = 0
    for ch in text:
        if ch == " ":
            width += 16 if size == 2 else 8
            continue
        g = font.get((ord(ch), size))
        width += g[2] if g else (16 if size == 2 else 8)
    return width


def draw_text(dst, font, x, y, text, size, color):
    pix = dst.load()
    for ch in text:
        if ch == " ":
            x += 16 if size == 2 else 8
            continue
        g = font.get((ord(ch), size))
        if g is None:
            x += 16 if size == 2 else 8
            continue
        w, h, advance, bits = g
        stride = (w + 7) // 8
        for row in range(h):
            yy = y + row
            if yy < 0 or yy >= H:
                continue
            rowb = bits[row * stride : (row + 1) * stride]
            for col in range(w):
                if rowb[col >> 3] & (0x80 >> (col & 7)):
                    xx = x + col
                    if 0 <= xx < W:
                        pix[xx, yy] = (*color, 255)
        x += advance


def center(dst, font, y, text, size, color):
    draw_text(dst, font, (W - measure(font, text, size)) // 2, y, text, size, color)


def save(img, name):
    OUT.mkdir(exist_ok=True)
    big = img.resize((W * 4, H * 4), Image.NEAREST)
    path = OUT / name
    big.save(path)
    img.save(OUT / name.replace(".png", "_1x.png"))
    print(path)


def main():
    bg = unpack565((GEN / "bg.rgb565").read_bytes())
    dim = unpack565((GEN / "bg_dim.rgb565").read_bytes())
    sprites = load_sprites((GEN / "sprites.bin").read_bytes())
    font = load_font((GEN / "font.bin").read_bytes())

    tank = bg.copy()
    plants = [(6, kSpA, 20, 12), (70, kSpB, 90, 7), (148, kSpA, 160, 12), (196, kSpB, 40, 7)]
    for x, sid, phase, amp in plants:
        sp = sprites[sid]
        blit_sway(tank, sp, x, H - sp.size[1] + 4, phase, amp)
    # 同时最多三条，头朝游动方向
    fish = [
        (40, 64, kClownS, True, 30),
        (150, 118, kBlueS, False, 80),
        (78, 176, kYellowS, True, 140),
    ]
    for x, y, sid, face_right, phase in fish:
        sp = sprites[sid]
        blit_fish(tank, sp, x, y, face_right, phase, 5)
    for bx, by in ((64, 80), (150, 48), (200, 110), (30, 150)):
        blit(tank, sprites[kBubble], bx, by)
    for px, py in ((120, 40), (168, 72)):
        blit(tank, sprites[kPellet], px, py)
    save(tank, "tank.png")

    info = dim.copy()
    label = (170, 214, 226)
    white = (245, 248, 252)
    center(info, font, 8, "时间", 0, label)
    center(info, font, 30, "10:32", 2, white)
    center(info, font, 100, "2026-12-11", 1, white)
    draw_text(info, font, 16, 148, "温度", 0, label)
    draw_text(info, font, 96, 140, "26.4°C", 1, white)
    draw_text(info, font, 16, 184, "湿度", 0, label)
    draw_text(info, font, 96, 176, "48%", 1, white)
    center(info, font, 214, "长按 BOOT 切换", 0, label)
    save(info, "info.png")


kClown, kClownS, kBlue, kBlueS, kYellow, kYellowS, kTetra, kTetraS = range(8)
kShark, kSpA, kSpB, kBubble, kPellet = 8, 9, 10, 11, 12

if __name__ == "__main__":
    main()
