#!/usr/bin/env python3
"""生成 240x240 背景、鱼精灵和点阵字，供 ESP32-C3 固件直接映射。"""

import math
import struct
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "main" / "generated"
FONT_PATH = "/System/Library/Fonts/STHeiti Light.ttc"
W = H = 240

# 与 main/assets.hpp 里的 SpriteId 顺序一致
SPRITES = [
    "clown",
    "clown_s",
    "blue",
    "blue_s",
    "yellow",
    "yellow_s",
    "tetra",
    "tetra_s",
    "shark",
    "plant_a",
    "plant_b",
    "bubble",
    "pellet",
]


def rgb565(r, g, b):
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def mix(c0, c1, t):
    return tuple(int(a + (b - a) * t) for a, b in zip(c0, c1))


def clamp01(v):
    return 0.0 if v < 0 else 1.0 if v > 1 else v


def ell(px, py, cx, cy, rx, ry):
    if rx <= 0 or ry <= 0:
        return 99.0
    dx = (px - cx) / rx
    dy = (py - cy) / ry
    return dx * dx + dy * dy


def cov_ell(px, py, cx, cy, rx, ry, feather=0.18):
    d = ell(px, py, cx, cy, rx, ry)
    if d >= 1:
        return 0.0
    edge = 1 - feather
    if d <= edge:
        return 1.0
    return (1 - d) / feather


def over(dst_rgb, dst_a, src_rgb, src_a):
    if src_a <= 0:
        return dst_rgb, dst_a
    if src_a >= 1 and dst_a <= 0:
        return src_rgb, 1.0
    a = src_a + dst_a * (1 - src_a)
    if a <= 0:
        return dst_rgb, 0.0
    rgb = tuple(
        (s * src_a + d * dst_a * (1 - src_a)) / a for s, d in zip(src_rgb, dst_rgb)
    )
    return rgb, a


class Canvas:
    def __init__(self, w, h):
        self.w = w
        self.h = h
        self.rgb = [(0, 0, 0)] * (w * h)
        self.a = [0.0] * (w * h)

    def paint(self, fn, scale=2):
        acc_r = [0.0] * (self.w * self.h)
        acc_g = [0.0] * (self.w * self.h)
        acc_b = [0.0] * (self.w * self.h)
        acc_a = [0.0] * (self.w * self.h)
        n = scale * scale
        for sy in range(self.h * scale):
            for sx in range(self.w * scale):
                px = (sx + 0.5) / scale
                py = (sy + 0.5) / scale
                r, g, b, a = fn(px, py)
                if a <= 0:
                    continue
                i = (sy // scale) * self.w + (sx // scale)
                acc_r[i] += r * a
                acc_g[i] += g * a
                acc_b[i] += b * a
                acc_a[i] += a
        for i in range(self.w * self.h):
            if acc_a[i] <= 0:
                continue
            a = acc_a[i] / n
            self.rgb[i] = (
                int(acc_r[i] / acc_a[i]),
                int(acc_g[i] / acc_a[i]),
                int(acc_b[i] / acc_a[i]),
            )
            self.a[i] = a

    def to_bytes(self):
        rgb = bytearray()
        alpha = bytearray()
        for i in range(self.w * self.h):
            r, g, b = self.rgb[i]
            v = rgb565(r, g, b)
            rgb += struct.pack("<H", v)
            alpha.append(max(0, min(255, int(self.a[i] * 255 + 0.5))))
        return rgb, alpha

    def paste(self, other, dx, dy, flip=False):
        for y in range(other.h):
            yy = dy + y
            if yy < 0 or yy >= self.h:
                continue
            for x in range(other.w):
                sx = other.w - 1 - x if flip else x
                xx = dx + x
                if xx < 0 or xx >= self.w:
                    continue
                si = y * other.w + sx
                di = yy * self.w + xx
                rgb, a = over(self.rgb[di], self.a[di], other.rgb[si], other.a[si])
                self.rgb[di] = tuple(int(c) for c in rgb)
                self.a[di] = a


def rim(rgb, a):
    # 半透明边缘压暗，鱼在蓝水里轮廓更清楚
    if a <= 0:
        return rgb, 0
    if a < 0.85:
        rgb = mix((12, 30, 48), rgb, 0.35 + 0.65 * a)
    return rgb, a


def fish_clown(px, py, w, h):
    cx, cy = w * 0.40, h * 0.52
    body = cov_ell(px, py, cx, cy, w * 0.30, h * 0.34)
    tail = max(
        cov_ell(px, py, w * 0.78, h * 0.30, w * 0.16, h * 0.16),
        cov_ell(px, py, w * 0.78, h * 0.74, w * 0.16, h * 0.16),
    )
    # 尾柄
    ped = cov_ell(px, py, w * 0.66, cy, w * 0.10, h * 0.12)
    dorsal = cov_ell(px, py, w * 0.42, h * 0.16, w * 0.12, h * 0.16)
    pec = cov_ell(px, py, w * 0.34, h * 0.70, w * 0.08, h * 0.10)
    a = max(body, tail, ped, dorsal * 0.95, pec * 0.9)
    if a <= 0:
        return (0, 0, 0, 0)
    orange = (232, 112, 28)
    # 三条白带
    band_x = (px - (cx - w * 0.22)) / w
    stripe = 0
    for center in (0.22, 0.40, 0.56):
        d = abs(band_x - center)
        if d < 0.035:
            stripe = 1
        elif d < 0.055:
            stripe = max(stripe, (0.055 - d) / 0.02)
    col = mix(orange, (246, 244, 236), stripe)
    if stripe > 0.6:
        col = mix(col, (24, 24, 28), 0.15)
    # 肚子稍亮
    if py > cy:
        col = mix(col, (255, 190, 120), 0.18)
    # 眼睛
    eye = cov_ell(px, py, w * 0.24, h * 0.42, w * 0.045, h * 0.09)
    pupil = cov_ell(px, py, w * 0.25, h * 0.42, w * 0.022, h * 0.045)
    if eye > 0:
        col = mix(col, (250, 250, 248), eye)
        a = max(a, eye)
    if pupil > 0:
        col = mix(col, (20, 16, 16), pupil)
    col, a = rim(col, a)
    return (*col, a)


def fish_tang(px, py, w, h, body_col, tail_col):
    cx, cy = w * 0.42, h * 0.50
    body = cov_ell(px, py, cx, cy, w * 0.28, h * 0.40)
    tail = cov_ell(px, py, w * 0.80, cy, w * 0.16, h * 0.30)
    dorsal = cov_ell(px, py, w * 0.46, h * 0.12, w * 0.16, h * 0.14)
    anal = cov_ell(px, py, w * 0.48, h * 0.88, w * 0.14, h * 0.12)
    a = max(body, tail * 0.95, dorsal, anal)
    if a <= 0:
        return (0, 0, 0, 0)
    col = body_col if px < w * 0.68 else tail_col
    if body > 0 and px >= w * 0.62:
        col = mix(body_col, tail_col, clamp01((px - w * 0.62) / (w * 0.12)))
    # 调色盘状黑斑
    mark = cov_ell(px, py, w * 0.48, h * 0.58, w * 0.08, h * 0.10)
    if mark > 0 and body > 0:
        col = mix(col, (16, 18, 22), mark * 0.85)
    if py > cy and body > 0.8:
        col = mix(col, (255, 255, 255), 0.08)
    eye = cov_ell(px, py, w * 0.22, h * 0.42, w * 0.04, h * 0.07)
    pupil = cov_ell(px, py, w * 0.23, h * 0.42, w * 0.018, h * 0.035)
    if eye > 0:
        col = mix(col, (250, 250, 250), eye)
        a = max(a, eye)
    if pupil > 0:
        col = mix(col, (16, 16, 16), pupil)
    col, a = rim(col, a)
    return (*col, a)


def fish_tetra(px, py, w, h):
    cx, cy = w * 0.42, h * 0.52
    body = cov_ell(px, py, cx, cy, w * 0.32, h * 0.28)
    tail = cov_ell(px, py, w * 0.82, cy, w * 0.14, h * 0.22)
    a = max(body, tail)
    if a <= 0:
        return (0, 0, 0, 0)
    top = (36, 150, 196)
    belly = (214, 224, 214)
    t = clamp01((py - (cy - h * 0.20)) / (h * 0.40))
    col = mix(top, belly, t)
    # 红条
    stripe = math.exp(-((py - cy) ** 2) / (h * 0.035) ** 2)
    if px < w * 0.72:
        col = mix(col, (196, 42, 58), stripe * 0.92)
    eye = cov_ell(px, py, w * 0.20, h * 0.42, w * 0.035, h * 0.09)
    pupil = cov_ell(px, py, w * 0.21, h * 0.42, w * 0.016, h * 0.04)
    if eye > 0:
        col = mix(col, (250, 250, 250), eye)
        a = max(a, eye)
    if pupil > 0:
        col = mix(col, (16, 16, 16), pupil)
    col, a = rim(col, a)
    return (*col, a)


def fish_shark(px, py, w, h):
    cy = h * 0.56
    body = cov_ell(px, py, w * 0.42, cy, w * 0.34, h * 0.22)
    snout = cov_ell(px, py, w * 0.16, cy, w * 0.14, h * 0.12)
    tail = max(
        cov_ell(px, py, w * 0.86, h * 0.28, w * 0.12, h * 0.18),
        cov_ell(px, py, w * 0.86, h * 0.78, w * 0.11, h * 0.16),
    )
    dorsal = cov_ell(px, py, w * 0.48, h * 0.16, w * 0.08, h * 0.22)
    pec = cov_ell(px, py, w * 0.40, h * 0.78, w * 0.10, h * 0.10)
    a = max(body, snout, tail, dorsal, pec * 0.85)
    if a <= 0:
        return (0, 0, 0, 0)
    dorsal_col = (132, 142, 150)
    belly = (206, 210, 208)
    t = clamp01((py - h * 0.28) / (h * 0.45))
    col = mix(dorsal_col, belly, t)
    # 鳃线
    for gx in (0.30, 0.36, 0.42):
        if abs(px - w * gx) < 0.8 and h * 0.40 < py < h * 0.70 and body > 0.5:
            col = mix(col, (70, 78, 86), 0.7)
    eye = cov_ell(px, py, w * 0.18, h * 0.42, w * 0.028, h * 0.07)
    pupil = cov_ell(px, py, w * 0.185, h * 0.42, w * 0.012, h * 0.03)
    if eye > 0:
        col = mix(col, (240, 240, 236), eye)
        a = max(a, eye)
    if pupil > 0:
        col = mix(col, (20, 20, 20), pupil)
    col, a = rim(col, a)
    return (*col, a)


def plant_a(px, py, w, h):
    a = 0
    col = (28, 130, 78)
    for i, (ox, lean) in enumerate(((-6, 0.15), (0, -0.05), (6, 0.22), (-2, 0.02))):
        cx = w * 0.5 + ox + (h - py) * lean
        blade = cov_ell(px, py, cx, h * 0.62, w * 0.10, h * 0.48, feather=0.28)
        if blade > a:
            a = blade
            col = (36 + i * 8, 120 + i * 12, 70 + i * 6)
    if a <= 0:
        return (0, 0, 0, 0)
    return (*col, a * 0.92)


def plant_b(px, py, w, h):
    a = 0
    col = (20, 110, 72)
    leaves = [
        (w * 0.50, h * 0.55, w * 0.22, h * 0.28),
        (w * 0.30, h * 0.62, w * 0.16, h * 0.18),
        (w * 0.70, h * 0.60, w * 0.16, h * 0.20),
        (w * 0.48, h * 0.78, w * 0.10, h * 0.22),
    ]
    greens = [(24, 140, 78), (40, 160, 90), (18, 100, 64), (52, 150, 80)]
    for (cx, cy, rx, ry), g in zip(leaves, greens):
        c = cov_ell(px, py, cx, cy, rx, ry, feather=0.22)
        if c > a:
            a = c
            col = g
    if a <= 0:
        return (0, 0, 0, 0)
    return (*col, a)


def bubble_fn(px, py, w, h):
    cx = cy = w * 0.5
    d = ell(px, py, cx, cy, w * 0.42, h * 0.42)
    if d >= 1:
        return (0, 0, 0, 0)
    ring = abs(math.sqrt(d) - 0.72)
    a = clamp01(1 - ring / 0.22) * 0.85
    hi = cov_ell(px, py, w * 0.38, h * 0.36, w * 0.10, h * 0.08)
    col = mix((210, 236, 244), (255, 255, 255), hi)
    a = max(a, hi * 0.55)
    return (*col, a)


def jelly_fn(px, py, w, h, openness, ang):
    # openness 1 是伞盖摊开，0 是收起来。触手根部安静，波传到尖端。
    ry = h * 0.18 * (1.08 - 0.30 * openness)
    rx = w * 0.42 * (0.88 + 0.30 * openness)
    bell_cy = h * (0.30 - 0.04 * openness)
    bell = cov_ell(px, py, w * 0.50, bell_cy, rx, ry)
    cut = bell_cy + ry * 0.15
    if py > cut:
        bell *= max(0.0, 1 - (py - cut) / (h * 0.08))
    lip = cov_ell(px, py, w * 0.50, cut, rx * 0.92, max(h * 0.05, 0.8))
    spots = 0
    for cx, cy, r in ((0.38, 0.16, 0.07), (0.62, 0.14, 0.06), (0.50, 0.22, 0.055)):
        spots = max(
            spots,
            cov_ell(px, py, w * cx, bell_cy - h * 0.04 + h * cy * 0.2, max(w * r, 0.7), max(h * r, 0.7)),
        )
    tent = 0
    length = 0.50 + 0.08 * openness
    specs = ((0.30, -1.0, 0.0), (0.43, -0.35, 1.3), (0.57, 0.35, 2.4), (0.70, 1.0, 3.6))
    for cx, side, phase in specs:
        for k in range(16):
            t = k / 15
            yy = 0.34 + t * length
            grow = t * t
            wave = math.sin(ang * 1.35 - t * 4.2 + phase)
            xx = cx + side * 0.06 * grow + 0.08 * wave * grow
            rad_x = max(w * (0.045 - t * 0.018), 0.85)
            tent = max(tent, cov_ell(px, py, w * xx, h * yy, rad_x, max(h * 0.035, 0.7), feather=0.5))
    if tent > bell and tent > lip and tent > spots:
        glow = 0.6 + 0.4 * tent
        return (186, 246, 255, min(1.0, tent * glow))
    a = max(bell, lip * 0.85, spots)
    if a <= 0:
        return (0, 0, 0, 0)
    col = mix((150, 206, 226), (214, 176, 224), clamp01(px / w))
    if lip > 0.35 and py > h * 0.22:
        col = mix(col, (236, 224, 246), 0.4)
    if spots > 0.35:
        col = mix(col, (255, 246, 214), spots * 0.75)
    col, a = rim(col, min(a, 0.94))
    return (*col, a)


def make_jelly_frames():
    # 0..3 歇着，伞盖张开，触手自己摆。4..7 撑一下。
    w, h = 26, 34
    frames = []
    poses = [(1.0, 0.0), (1.0, 1.6), (0.92, 3.2), (0.85, 4.8), (0.70, 5.2), (0.32, 5.8), (0.08, 6.3), (0.48, 6.9)]
    for openness, ang in poses:
        c = Canvas(w, h)
        c.paint(lambda p, q, openness=openness, ang=ang: jelly_fn(p, q, w, h, openness, ang), scale=3)
        frames.append(c)
        print(f"sprite jelly {w}x{h} open {openness:.2f}")
    return frames


def pellet_fn(px, py, w, h):
    a = cov_ell(px, py, w * 0.5, h * 0.52, w * 0.42, h * 0.40, feather=0.25)
    if a <= 0:
        return (0, 0, 0, 0)
    col = (176, 120, 48)
    hi = cov_ell(px, py, w * 0.38, h * 0.36, w * 0.12, h * 0.10)
    col = mix(col, (220, 180, 90), hi * 0.8)
    return (*col, a)


def make_sprite(kind, w, h):
    c = Canvas(w, h)
    painters = {
        "clown": lambda p, q: fish_clown(p, q, w, h),
        "blue": lambda p, q: fish_tang(p, q, w, h, (28, 104, 214), (244, 196, 32)),
        "yellow": lambda p, q: fish_tang(p, q, w, h, (244, 196, 28), (255, 214, 70)),
        "tetra": lambda p, q: fish_tetra(p, q, w, h),
        "shark": lambda p, q: fish_shark(p, q, w, h),
        "plant_a": lambda p, q: plant_a(p, q, w, h),
        "plant_b": lambda p, q: plant_b(p, q, w, h),
        "bubble": lambda p, q: bubble_fn(p, q, w, h),
        "pellet": lambda p, q: pellet_fn(p, q, w, h),
    }
    c.paint(painters[kind], scale=2 if kind != "pellet" else 3)
    return c


def half(src):
    w = max(2, src.w // 2)
    h = max(2, src.h // 2)
    dst = Canvas(w, h)
    for y in range(h):
        for x in range(w):
            acc = [0, 0, 0, 0.0]
            for oy in (0, 1):
                for ox in (0, 1):
                    sx = min(src.w - 1, x * 2 + ox)
                    sy = min(src.h - 1, y * 2 + oy)
                    i = sy * src.w + sx
                    a = src.a[i]
                    acc[0] += src.rgb[i][0] * a
                    acc[1] += src.rgb[i][1] * a
                    acc[2] += src.rgb[i][2] * a
                    acc[3] += a
            i = y * w + x
            if acc[3] <= 0:
                continue
            dst.rgb[i] = tuple(int(acc[k] / acc[3]) for k in range(3))
            dst.a[i] = acc[3] / 4
    return dst


def hash2(x, y):
    n = (x * 374761393 + y * 668265263) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    return (n & 255) / 255.0


def make_background(dim=False):
    # 棱镜里黑色等于空。鱼缸只留发光的点，时间页是纯黑。
    img = [(0, 0, 0)] * (W * H)
    if not dim:
        for y in range(H):
            for x in range(W):
                n = hash2(x, y)
                if n > 0.993:
                    img[y * W + x] = (230, 245, 255)
    raw = bytearray()
    for r, g, b in img:
        raw += struct.pack("<H", rgb565(r, g, b))
    return raw, img


def pack_sprites(canvases):
    header = bytearray()
    blobs = bytearray()
    count = len(canvases)
    entries = bytearray()
    # 先占位，写完再回填偏移
    data_start = 8 + count * 16
    cursor = data_start
    chunks = []
    for i, c in enumerate(canvases):
        rgb, alpha = c.to_bytes()
        if cursor % 2:
            cursor += 1
        rgb_off = cursor
        cursor += len(rgb)
        a_off = cursor
        cursor += len(alpha)
        entries += struct.pack("<HHHHII", i, c.w, c.h, 0, rgb_off, a_off)
        chunks.append((rgb_off, rgb, a_off, alpha))
    blob = bytearray(cursor)
    blob[0:4] = b"FSP1"
    blob[4:8] = struct.pack("<HH", count, 0)
    blob[8 : 8 + len(entries)] = entries
    for rgb_off, rgb, a_off, alpha in chunks:
        blob[rgb_off : rgb_off + len(rgb)] = rgb
        blob[a_off : a_off + len(alpha)] = alpha
    return blob


def render_font():
    groups = [
        (0, 22, "时间温度湿度未联网短按切换场景对时中 BOOT"),
        (1, 32, "0123456789:.-°C%"),
        (2, 64, "0123456789:"),
    ]
    glyphs = []
    for size_id, px, chars in groups:
        font = ImageFont.truetype(FONT_PATH, px, index=0)
        ascent, descent = font.getmetrics()
        canvas_h = ascent + descent
        seen = set()
        for ch in chars:
            if ch == " " or ch in seen:
                continue
            seen.add(ch)
            img = Image.new("L", (px * 3, canvas_h), 0)
            draw = ImageDraw.Draw(img)
            draw.text((2, ascent), ch, font=font, fill=255, anchor="ls")
            bbox = img.getbbox()
            if not bbox:
                continue
            # 只裁左右，上下留在同一条基线上，横线和度数才不会跑到字顶。
            crop = img.crop((bbox[0], 0, bbox[2], canvas_h))
            w, h = crop.size
            bits = bytearray()
            stride = (w + 7) // 8
            pxdata = crop.tobytes()
            for y in range(h):
                row = bytearray(stride)
                for x in range(w):
                    if pxdata[y * w + x] > 96:
                        row[x >> 3] |= 0x80 >> (x & 7)
                bits += row
            glyphs.append((ord(ch), size_id, w, h, w + 2, bits))
    count = len(glyphs)
    data_start = 8 + count * 12
    cursor = data_start
    entries = bytearray()
    bits_all = bytearray()
    for cp, size_id, w, h, advance, bits in glyphs:
        entries += struct.pack("<HBBBBHI", cp, size_id, w, h, advance, len(bits), cursor)
        bits_all += bits
        cursor += len(bits)
    blob = bytearray()
    blob += b"FNT1"
    blob += struct.pack("<HH", count, 0)
    blob += entries
    blob += bits_all
    return blob


def preview(bg_img, sprites):
    canvas = Canvas(W, H)
    canvas.rgb = list(bg_img)
    canvas.a = [1.0] * (W * H)
    by_name = dict(zip(SPRITES, sprites))
    plants = [(12, 158, "plant_a"), (168, 188, "plant_b"), (70, 176, "plant_a"), (200, 150, "plant_b")]
    for x, y, name in plants:
        sp = by_name[name]
        canvas.paste(sp, x, y)
    samples = [
        (30, 48, "tetra_s", False),
        (150, 40, "clown_s", True),
        (90, 78, "blue_s", False),
        (40, 120, "yellow", False),
        (150, 130, "clown", True),
        (70, 150, "tetra", False),
        (20, 96, "shark", False),
    ]
    for x, y, name, flip in samples:
        canvas.paste(by_name[name], x, y, flip=flip)
    im = Image.new("RGB", (W, H))
    im.putdata(tuple(tuple(int(c) for c in p) for p in canvas.rgb))
    path = Path("/tmp/tank_preview.png")
    im.save(path)
    print("preview", path)


def make_tree():
    """和 preview/tree.png 同一棵静态树，灯和雪由固件每帧再画。"""
    rgb = [(0, 0, 0)] * (W * H)
    alpha = [0.0] * (W * H)

    def over(x, y, col, a):
        if a <= 0 or x < 0 or y < 0 or x >= W or y >= H:
            return
        i = y * W + x
        dr, dg, db = rgb[i]
        da = alpha[i]
        out_a = a + da * (1 - a)
        if out_a <= 0:
            return
        rgb[i] = tuple(int((c * a + d * da * (1 - a)) / out_a) for c, d in zip(col, (dr, dg, db)))
        alpha[i] = out_a

    def stamp_ell(cx, cy, rx, ry, col, a=1.0, feather=0.28):
        x0, x1 = int(cx - rx - 2), int(cx + rx + 3)
        y0, y1 = int(cy - ry - 2), int(cy + ry + 3)
        for y in range(y0, y1):
            for x in range(x0, x1):
                cover = cov_ell(x + 0.5, y + 0.5, cx, cy, rx, ry, feather) * a
                if cover > 0.04:
                    over(x, y, col, cover)

    def tier(apex_x, apex_y, half_w, tier_h, lean=0.0):
        for y in range(int(apex_y), int(apex_y + tier_h + 2)):
            t = (y + 0.5 - apex_y) / tier_h
            if t < 0 or t > 1.05:
                continue
            half = half_w * max(t, 0.04)
            cx = apex_x + lean * (y - apex_y)
            for x in range(int(cx - half - 2), int(cx + half + 3)):
                dx = abs(x + 0.5 - cx)
                if dx > half + 1.2:
                    continue
                edge = clamp01(1 - dx / half)
                tip = clamp01((edge - 0.55) * 2.2)
                n = hash2(x * 2, y * 2)
                col = mix((16, 92, 54), (58, 168, 96), 0.35 + 0.4 * n)
                col = mix(col, (132, 214, 146), tip * 0.85)
                if n > 0.82 and edge > 0.45:
                    col = mix(col, (186, 230, 176), 0.45)
                over(x, y, col, clamp01(edge * 2.4) * (0.92 if t < 0.08 else 1.0))

    def bauble(cx, cy, r, col, hi):
        stamp_ell(cx, cy, r, r * 1.08, col, 1.0, 0.22)
        stamp_ell(cx - r * 0.28, cy - r * 0.32, r * 0.38, r * 0.28, hi, 0.9, 0.35)
        stamp_ell(cx, cy - r * 1.05, r * 0.28, r * 0.22, (210, 186, 120), 0.85, 0.3)

    tier(120, 40, 22, 40, 0.02)
    tier(120, 68, 36, 48, -0.01)
    tier(121, 104, 50, 54, 0.015)
    tier(120, 144, 64, 52, -0.01)
    stamp_ell(120, 198, 6, 16, (92, 58, 36), 1.0, 0.35)
    stamp_ell(120, 196, 3.2, 12, (128, 84, 52), 0.7, 0.4)
    stamp_ell(120, 30, 7.2, 7.2, (255, 196, 72), 1.0, 0.45)
    stamp_ell(120, 30, 11, 2.2, (255, 220, 120), 0.95, 0.4)
    stamp_ell(120, 30, 2.2, 11, (255, 220, 120), 0.95, 0.4)
    stamp_ell(120, 30, 3.2, 3.2, (255, 248, 220), 1.0, 0.3)
    bauble(104, 86, 5.2, (214, 64, 78), (255, 210, 206))
    bauble(138, 112, 4.6, (232, 186, 64), (255, 244, 200))
    bauble(96, 138, 5.4, (90, 206, 214), (220, 250, 252))
    bauble(146, 162, 5.0, (78, 122, 214), (206, 224, 255))
    bauble(112, 176, 4.4, (214, 120, 168), (255, 220, 236))
    bauble(132, 148, 3.8, (236, 112, 64), (255, 220, 180))

    minx, miny, maxx, maxy = W, H, 0, 0
    for y in range(H):
        row = y * W
        for x in range(W):
            if alpha[row + x] > 0.03:
                minx = min(minx, x)
                miny = min(miny, y)
                maxx = max(maxx, x)
                maxy = max(maxy, y)
    pad = 2
    ox = max(0, minx - pad)
    oy = max(0, miny - pad)
    x1 = min(W, maxx + 1 + pad)
    y1 = min(H, maxy + 1 + pad)
    canvas = Canvas(x1 - ox, y1 - oy)
    for y in range(canvas.h):
        for x in range(canvas.w):
            src = (y + oy) * W + (x + ox)
            canvas.rgb[y * canvas.w + x] = rgb[src]
            canvas.a[y * canvas.w + x] = alpha[src]
    print(f"sprite tree {canvas.w}x{canvas.h} at {ox},{oy}")
    return canvas


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    sizes = {
        "clown": (76, 36),
        "blue": (68, 46),
        "yellow": (66, 44),
        "tetra": (80, 28),
        "shark": (112, 42),
        "plant_a": (36, 82),
        "plant_b": (48, 52),
        "bubble": (16, 16),
        "pellet": (8, 8),
    }
    made = {}
    for name, (w, h) in sizes.items():
        made[name] = make_sprite(name, w, h)
        print(f"sprite {name} {w}x{h}")
    for name in ("clown", "blue", "yellow", "tetra"):
        made[name + "_s"] = half(made[name])
        print(f"sprite {name}_s {made[name + '_s'].w}x{made[name + '_s'].h}")

    ordered = [made[n] for n in SPRITES]
    ordered.extend(make_jelly_frames())
    ordered.append(make_tree())
    (OUT / "sprites.bin").write_bytes(pack_sprites(ordered))
    bg, bg_img = make_background(False)
    dim, _ = make_background(True)
    (OUT / "bg.rgb565").write_bytes(bg)
    (OUT / "bg_dim.rgb565").write_bytes(dim)
    (OUT / "font.bin").write_bytes(render_font())
    preview(bg_img, ordered)
    print("wrote", OUT)


if __name__ == "__main__":
    main()
