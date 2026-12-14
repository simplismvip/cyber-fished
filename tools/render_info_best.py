#!/usr/bin/env python3
"""信息场景修订稿：点阵字，时钟含会跳的秒，数字用中黑，单位和标题更小。"""

from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

from render_preview import GEN, H, W, unpack565

OUT = Path(__file__).resolve().parents[1] / "preview"
LIGHT = "/System/Library/Fonts/STHeiti Light.ttc"
MEDIUM = "/System/Library/Fonts/STHeiti Medium.ttc"
# index 1 是黑体-简
SC = 1


class Glyph:
    def __init__(self, bits, w, h, advance):
        self.bits = bits
        self.w = w
        self.h = h
        self.advance = advance


def raster(ch, px, path):
    font = ImageFont.truetype(path, px, index=SC)
    ascent, descent = font.getmetrics()
    canvas_h = ascent + descent
    img = Image.new("L", (px * 3, canvas_h), 0)
    draw = ImageDraw.Draw(img)
    draw.text((2, ascent), ch, font=font, fill=255, anchor="ls")
    bbox = img.getbbox()
    if not bbox:
        return Glyph(b"", 0, canvas_h, px // 2)
    crop = img.crop((bbox[0], 0, bbox[2], canvas_h))
    w, h = crop.size
    stride = (w + 7) // 8
    raw = crop.tobytes()
    bits = bytearray()
    for y in range(h):
        row = bytearray(stride)
        for x in range(w):
            if raw[y * w + x] > 96:
                row[x >> 3] |= 0x80 >> (x & 7)
        bits += row
    return Glyph(bytes(bits), w, h, w + 2)


class Face:
    def __init__(self, px, path):
        self.px = px
        self.path = path
        self.cache = {}

    def glyph(self, ch):
        g = self.cache.get(ch)
        if g is None:
            g = raster(ch, self.px, self.path)
            self.cache[ch] = g
        return g

    def measure(self, text):
        return sum(self.glyph(ch).advance for ch in text)


def blit_bold(img, face, x, y, text, color, weight=1):
    for dx in range(weight, 0, -1):
        blit(img, face, x + dx, y, text, color)
    end = blit(img, face, x, y, text, color)
    return end + weight


def blit(img, face, x, y, text, color):
    pix = img.load()
    for ch in text:
        g = face.glyph(ch)
        stride = (g.w + 7) // 8
        for row in range(g.h):
            yy = y + row
            if yy < 0 or yy >= H:
                continue
            rowb = g.bits[row * stride : (row + 1) * stride]
            for col in range(g.w):
                if rowb and (rowb[col >> 3] & (0x80 >> (col & 7))):
                    xx = x + col
                    if 0 <= xx < W:
                        pix[xx, yy] = (*color, 255)
        x += g.advance
    return x


def plot(pix, x, y, color):
    if 0 <= x < W and 0 <= y < H:
        pix[x, y] = (*color, 255)


def fill_ell(pix, cx, cy, rx, ry, color):
    if rx < 0 or ry < 0:
        return
    for y in range(cy - ry, cy + ry + 1):
        if y < 0 or y >= H:
            continue
        dy = y - cy
        inner = ry * ry - dy * dy
        if inner < 0:
            continue
        span = int((rx * (inner**0.5)) / ry) if ry else 0
        for x in range(max(0, cx - span), min(W, cx + span + 1)):
            pix[x, y] = (*color, 255)


def round_rect(pix, x, y, w, h, r, fill, border):
    def inside(px, py):
        if px < x or py < y or px >= x + w or py >= y + h:
            return False
        cx = x + r if px < x + r else (x + w - 1 - r if px >= x + w - r else px)
        cy = y + r if py < y + r else (y + h - 1 - r if py >= y + h - r else py)
        dx, dy = px - cx, py - cy
        return dx * dx + dy * dy <= r * r

    for py in range(y, y + h):
        for px in range(x, x + w):
            if not inside(px, py):
                continue
            edge = (
                not inside(px - 1, py)
                or not inside(px + 1, py)
                or not inside(px, py - 1)
                or not inside(px, py + 1)
            )
            pix[px, py] = (*(border if edge else fill), 255)


def thermo(pix, x, y):
    for i in range(12):
        plot(pix, x + 3, y + i, (245, 248, 252))
        plot(pix, x + 4, y + i, (255, 90, 70))
        plot(pix, x + 5, y + i, (255, 90, 70))
    fill_ell(pix, x + 4, y + 16, 5, 5, (255, 72, 64))
    fill_ell(pix, x + 4, y + 16, 2, 2, (255, 180, 160))


def drop(pix, x, y):
    fill_ell(pix, x, y + 9, 7, 7, (70, 190, 255))
    for i in range(9):
        half = 1 + i // 2
        for dx in range(-half, half + 1):
            plot(pix, x + dx, y + i, (90, 205, 255))
    fill_ell(pix, x - 2, y + 7, 2, 2, (230, 248, 255))


def hills(pix, tick=0):
    fill_ell(pix, 40, 250, 70, 28, (36, 150, 62))
    fill_ell(pix, 130, 256, 90, 32, (52, 176, 74))
    fill_ell(pix, 210, 252, 60, 26, (40, 160, 68))
    for i in range(12):
        plot(pix, 120, 214 + i, (40, 140, 50))
        plot(pix, 121, 214 + i, (40, 140, 50))
    fill_ell(pix, 114, 216, 8, 4, (90, 210, 80))
    fill_ell(pix, 128, 216, 8, 4, (110, 220, 90))
    stars = (
        (28, 214, (80, 220, 120), 0),
        (58, 220, (60, 190, 90), 24),
        (186, 218, (255, 196, 64), 48),
        (206, 224, (70, 200, 100), 16),
    )
    for cx, cy, col, phase in stars:
        wave = (tick + phase) & 63
        up = wave if wave < 32 else 63 - wave
        bri = 40 + up * 6
        shade = tuple(c * bri // 255 for c in col)
        rad = 2 if bri > 160 else 1
        fill_ell(pix, cx, cy, rad, rad, shade)


def blend(pix, x, y, color, alpha):
    if not (0 <= x < W and 0 <= y < H) or alpha <= 0:
        return
    dr, dg, db, _ = pix[x, y]
    t = alpha / 255
    pix[x, y] = (
        int(dr + (color[0] - dr) * t),
        int(dg + (color[1] - dg) * t),
        int(db + (color[2] - db) * t),
        255,
    )


def arc(pix, cx, cy):
    # 两侧淡、中间深。离中心越远越透明。
    half = 84
    for x in range(cx - half, cx + half):
        dx = (x - cx) / half
        y = cy + int(dx * dx * 8)
        fade = max(0.0, 1 - dx * dx)
        for t, gain, shade in (
            (-1, 0.45, (40, 120, 220)),
            (0, 1.0, (150, 210, 255)),
            (1, 0.45, (40, 120, 220)),
        ):
            blend(pix, x, y + t, shade, int(255 * fade * gain))


def sky_stars(pix, tick):
    stars = (
        (16, 12, (245, 248, 252), 8),
        (120, 10, (255, 255, 255), 40),
        (224, 14, (200, 220, 255), 22),
        (36, 24, (255, 226, 160), 54),
        (204, 22, (220, 235, 255), 14),
        (10, 78, (245, 248, 252), 30),
        (230, 84, (180, 210, 255), 46),
        (12, 112, (255, 220, 150), 6),
        (228, 118, (230, 240, 255), 36),
    )
    for cx, cy, col, phase in stars:
        wave = (tick + phase) & 63
        up = wave if wave < 32 else 63 - wave
        bri = 40 + up * 6
        shade = tuple(c * bri // 255 for c in col)
        rad = 2 if bri > 160 else 1
        fill_ell(pix, cx, cy, rad, rad, shade)


def frame(second, date_face, clock_face, label_face, num_face, unit_face, tick=0):
    img = unpack565((GEN / "bg_dim.rgb565").read_bytes())
    pix = img.load()
    white = (245, 248, 252)
    label = (170, 214, 226)
    sky_stars(pix, tick)

    date = "2026年12月14日"
    blit(img, date_face, (W - date_face.measure(date)) // 2, 32, date, white)

    clock = f"14:30:{second:02d}"
    clock_weight = 2
    cw = clock_face.measure(clock) + clock_weight
    ch = clock_face.glyph("0").h
    clock_y = 62
    blit_bold(img, clock_face, (W - cw) // 2, clock_y, clock, white, clock_weight)
    arc(pix, 120, clock_y + ch + 6)

    card_y = 142
    card_h = 56
    card_w = 100
    gap = 12
    left = (W - card_w * 2 - gap) // 2
    for i in range(2):
        round_rect(pix, left + i * (card_w + gap), card_y, card_w, card_h, 10, (10, 28, 62), (48, 110, 180))

    num_h = num_face.glyph("0").h
    unit_h = unit_face.glyph("C").h
    pad = 10
    unit_gap = 6

    def card_text(index, title, number, unit):
        x = left + index * (card_w + gap) + pad
        blit(img, label_face, x, card_y + 6, title, label)
        num_y = card_y + 24
        end = blit_bold(img, num_face, x, num_y, number, white)
        blit(img, unit_face, end + unit_gap, num_y + num_h - unit_h, unit, white)

    card_text(0, "温度", "23.5", "°C")
    card_text(1, "湿度", "48", "%")

    hills(pix, tick)
    return img


def main():
    date_face = Face(16, LIGHT)
    clock_face = Face(48, MEDIUM)
    label_face = Face(14, LIGHT)
    num_face = Face(26, MEDIUM)
    unit_face = Face(15, LIGHT)

    OUT.mkdir(exist_ok=True)
    still = frame(45, date_face, clock_face, label_face, num_face, unit_face)
    still.resize((W * 4, H * 4), Image.NEAREST).save(OUT / "info_best.png")
    still.save(OUT / "info_best_1x.png")

    frames = []
    for i in range(16):
        shot = frame(45 + i // 8, date_face, clock_face, label_face, num_face, unit_face, i * 4)
        frames.append(shot.resize((W * 3, H * 3), Image.NEAREST))
    frames[0].save(
        OUT / "info_best.gif",
        save_all=True,
        append_images=frames[1:],
        duration=120,
        loop=0,
        disposal=2,
    )
    print(OUT / "info_best.png")
    print(OUT / "info_best.gif")


if __name__ == "__main__":
    main()
