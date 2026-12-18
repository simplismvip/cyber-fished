#!/usr/bin/env python3
"""小花天气预览。草的形状跟鱼缸相同，花长在草里，远处一棵树。只在电脑上画。"""

import math
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

W = H = 240
SCALE = 3
FPS = 10

PALETTES = {
    "spring": {
        "stem": (32, 124, 70),
        "leaf": (44, 150, 82),
        "vein": (18, 96, 52),
        "grass": [
            (36, 120, 70),
            (44, 132, 82),
            (18, 100, 64),
            (52, 150, 80),
        ],
        "canopy": (34, 92, 58),
        "canopy_hi": (52, 118, 72),
        "trunk": (78, 56, 34),
        "soil": (28, 78, 44),
        "deep": (12, 36, 24),
    },
    "autumn": {
        "stem": (112, 96, 36),
        "leaf": (196, 148, 36),
        "vein": (140, 88, 24),
        "grass": [
            (168, 124, 32),
            (196, 148, 40),
            (140, 100, 24),
            (214, 164, 48),
        ],
        "canopy": (150, 96, 28),
        "canopy_hi": (186, 128, 36),
        "trunk": (92, 60, 32),
        "soil": (86, 58, 28),
        "deep": (42, 28, 16),
    },
    "winter": {
        "stem": (118, 138, 132),
        "leaf": (168, 184, 176),
        "vein": (96, 114, 110),
        "grass": [
            (150, 166, 160),
            (176, 190, 184),
            (124, 140, 134),
            (196, 206, 200),
        ],
        "canopy": (132, 146, 150),
        "canopy_hi": (210, 220, 224),
        "trunk": (92, 80, 70),
        "soil": (196, 206, 210),
        "deep": (118, 128, 136),
    },
}

# 跟鱼缸同一套尺寸：plant_a 36×82，plant_b 48×52。y 贴着底边。
BACK = (
    ("a", 0, 0.0, 0.32),
    ("a", 46, 1.4, 0.28),
    ("b", 24, 2.2, 0.22),
    ("a", 156, 0.7, 0.30),
    ("b", 186, 1.8, 0.20),
    ("a", 206, 2.6, 0.34),
)
FRONT = (
    ("b", 96, 0.5, 0.24),
    ("a", 124, 2.0, 0.30),
)

CLIPS = (
    ("晴", "spring", "clear", 14),
    ("多云", "spring", "cloud", 14),
    ("大风", "spring", "wind", 16),
    ("下雨", "spring", "rain", 16),
    ("打雷", "spring", "thunder", 16),
    ("秋雨", "autumn", "rain", 16),
    ("冬雪", "winter", "snow", 18),
)


def clamp01(v):
    return 0.0 if v < 0 else 1.0 if v > 1 else v


def cov_ell(px, py, cx, cy, rx, ry, feather=0.18):
    if rx <= 0 or ry <= 0:
        return 0.0
    dx = (px - cx) / rx
    dy = (py - cy) / ry
    d = dx * dx + dy * dy
    if d >= 1:
        return 0.0
    edge = 1 - feather
    if d <= edge:
        return 1.0
    return (1 - d) / feather


def cov_rot(px, py, cx, cy, rx, ry, ang, feather=0.2):
    c = math.cos(ang)
    s = math.sin(ang)
    dx = px - cx
    dy = py - cy
    return cov_ell(dx * c + dy * s, -dx * s + dy * c, 0, 0, rx, ry, feather)


def over(dst, da, src, sa):
    if sa <= 0:
        return dst, da
    a = sa + da * (1 - sa)
    if a <= 0:
        return dst, 0.0
    rgb = tuple((s * sa + d * da * (1 - sa)) / a for s, d in zip(src, dst))
    return rgb, a


def plant_a_pixel(px, py, w, h, colors):
    best_a = 0.0
    col = colors[0]
    for i, (ox, lean) in enumerate(((-6, 0.15), (0, -0.05), (6, 0.22), (-2, 0.02))):
        cx = w * 0.5 + ox + (h - py) * lean
        blade = cov_ell(px, py, cx, h * 0.62, w * 0.10, h * 0.48, 0.28)
        if blade > best_a:
            best_a = blade
            col = colors[i % 4]
    return col, best_a * 0.92


def plant_b_pixel(px, py, w, h, colors):
    leaves = (
        (w * 0.50, h * 0.55, w * 0.22, h * 0.28),
        (w * 0.30, h * 0.62, w * 0.16, h * 0.18),
        (w * 0.70, h * 0.60, w * 0.16, h * 0.20),
        (w * 0.48, h * 0.78, w * 0.10, h * 0.22),
    )
    best_a = 0.0
    col = colors[0]
    for i, (cx, cy, rx, ry) in enumerate(leaves):
        c = cov_ell(px, py, cx, cy, rx, ry, 0.22)
        if c > best_a:
            best_a = c
            col = colors[i % 4]
    return col, best_a


def flower_pixel(px, py, w, h, pal, fog=0.0):
    s = h / 132.0
    mist = (150, 164, 174)

    def ink(color):
        if fog <= 0:
            return color
        return tuple(c * (1 - fog) + m * fog for c, m in zip(color, mist))

    cx = w * 0.50
    head = h * 0.30
    rgb, a = (0, 0, 0), 0.0
    rgb, a = over(rgb, a, ink(pal["stem"]), cov_ell(px, py, cx, h * 0.66, 2.0 * s, h * 0.36, 0.2))
    # 叶尖朝上，画在茎前面。
    leaves = (
        (cx - 9 * s, h * 0.58, 18 * s, 3.6 * s, -math.pi / 2 - 0.42),
        (cx + 10 * s, h * 0.62, 17 * s, 3.4 * s, -math.pi / 2 + 0.46),
    )
    for lx, ly, rx, ry, ang in leaves:
        rgb, a = over(rgb, a, ink(pal["leaf"]), cov_rot(px, py, lx, ly, rx, ry, ang, 0.2))
        rgb, a = over(rgb, a, ink(pal["vein"]), cov_rot(px, py, lx, ly, rx * 0.72, max(0.7, s), ang, 0.4) * 0.75)
    petals = ((214, 42, 48), (232, 72, 64), (184, 28, 38))
    for i in range(5):
        ang = -math.pi / 2 + i * math.tau / 5
        length = (15 + (i % 2) * 3) * s
        px0 = cx + math.cos(ang) * length * 0.62
        py0 = head + math.sin(ang) * length * 0.62
        rgb, a = over(rgb, a, ink(petals[i % 3]), cov_rot(px, py, px0, py0, length * 0.58, 6.4 * s, ang, 0.22))
    rgb, a = over(rgb, a, ink((255, 204, 46)), cov_ell(px, py, cx, head, 6.4 * s, 5.8 * s, 0.16))
    rgb, a = over(rgb, a, ink((255, 236, 150)), cov_ell(px, py, cx - s, head - s, 2.2 * s, 2.0 * s, 0.3))
    return rgb, a


def tree_pixel(px, py, w, h, pal, season):
    cx = w * 0.48
    rgb, a = (0, 0, 0), 0.0
    if season == "winter":
        rgb, a = over(rgb, a, pal["trunk"], cov_ell(px, py, cx, h * 0.72, 2.4, h * 0.30, 0.25))
        limbs = (
            (cx - 2, h * 0.46, 16, 1.3, -0.55),
            (cx + 2, h * 0.38, 13, 1.2, 0.7),
            (cx, h * 0.32, 11, 1.15, -0.15),
            (cx - 8, h * 0.40, 8, 1.1, -1.05),
            (cx + 7, h * 0.44, 9, 1.1, 1.0),
        )
        for lx, ly, rx, ry, ang in limbs:
            rgb, a = over(rgb, a, pal["trunk"], cov_rot(px, py, lx, ly, rx, ry, ang, 0.35))
            rgb, a = over(rgb, a, (236, 242, 246), cov_rot(px, py, lx - 2, ly - 3, 2.2, 1.6, ang, 0.3) * 0.8)
        return rgb, a
    blobs = (
        (cx, h * 0.36, w * 0.30, h * 0.24, pal["canopy"]),
        (cx - w * 0.14, h * 0.46, w * 0.20, h * 0.16, pal["canopy"]),
        (cx + w * 0.12, h * 0.44, w * 0.18, h * 0.15, pal["canopy_hi"]),
        (cx + w * 0.02, h * 0.28, w * 0.16, h * 0.14, pal["canopy_hi"]),
    )
    for bx, by, rx, ry, col in blobs:
        rgb, a = over(rgb, a, col, cov_ell(px, py, bx, by, rx, ry, 0.2))
    rgb, a = over(rgb, a, pal["trunk"], cov_ell(px, py, cx, h * 0.78, w * 0.045, h * 0.22, 0.22))
    return rgb, a


def raster(w, h, fn):
    img = bytearray(w * h * 4)
    for y in range(h):
        for x in range(w):
            rgb, alpha = fn(x + 0.5, y + 0.5, w, h)
            i = (y * w + x) * 4
            img[i] = int(rgb[0])
            img[i + 1] = int(rgb[1])
            img[i + 2] = int(rgb[2])
            img[i + 3] = int(clamp01(alpha) * 255)
    return w, h, img


def build(season):
    pal = PALETTES[season]
    colors = pal["grass"]
    return {
        "a": raster(36, 82, lambda x, y, w, h: plant_a_pixel(x, y, w, h, colors)),
        "b": raster(48, 52, lambda x, y, w, h: plant_b_pixel(x, y, w, h, colors)),
        "flower": raster(84, 112, lambda x, y, w, h: flower_pixel(x, y, w, h, pal)),
        "far": raster(54, 72, lambda x, y, w, h: flower_pixel(x, y, w, h, pal, 0.18)),
        "tree": raster(84, 96, lambda x, y, w, h: tree_pixel(x, y, w, h, pal, season)),
    }


def blend(buf, x, y, r, g, b, a):
    if a < 8 or x < 0 or y < 0 or x >= W or y >= H:
        return
    i = (y * W + x) * 3
    inv = 255 - a
    buf[i] = (r * a + buf[i] * inv) // 255
    buf[i + 1] = (g * a + buf[i + 1] * inv) // 255
    buf[i + 2] = (b * a + buf[i + 2] * inv) // 255


def blit(buf, sprite, dx, dy, phase, amp):
    sw, sh, img = sprite
    denom = max(1, sh - 1)
    for y in range(sh):
        from_root = denom - y
        bend = (from_root * from_root) / (denom * denom)
        shift = int(math.sin(phase - from_root * 0.018) * amp * bend)
        yy = dy + y
        if yy < 0 or yy >= H:
            continue
        row = y * sw
        for x in range(sw):
            i = (row + x) * 4
            a = img[i + 3]
            if a < 8:
                continue
            blend(buf, dx + x + shift, yy, img[i], img[i + 1], img[i + 2], a)


def plot(buf, x, y, color):
    x = int(x)
    y = int(y)
    if 0 <= x < W and 0 <= y < H:
        i = (y * W + x) * 3
        buf[i : i + 3] = bytes(color)


def disc(buf, cx, cy, r, color):
    r = int(round(r))
    cx = int(cx)
    cy = int(cy)
    if r <= 0:
        plot(buf, cx, cy, color)
        return
    r2 = r * r
    for y in range(max(0, cy - r), min(H, cy + r + 1)):
        yy = (y - cy) * (y - cy)
        for x in range(max(0, cx - r), min(W, cx + r + 1)):
            if (x - cx) * (x - cx) + yy <= r2:
                i = (y * W + x) * 3
                buf[i : i + 3] = bytes(color)


def fill_sky(buf, top, bottom):
    for y in range(H):
        u = y / (H - 1)
        color = bytes(int(top[i] + (bottom[i] - top[i]) * u) for i in range(3))
        buf[y * W * 3 : (y + 1) * W * 3] = color * W


def sky_for(kind, season, flash):
    if season == "winter":
        top, bottom = (168, 182, 190), (46, 58, 72)
    elif season == "autumn":
        top, bottom = (118, 124, 138), (28, 30, 42)
    elif kind == "clear":
        top, bottom = (112, 168, 210), (18, 36, 64)
    elif kind == "cloud":
        top, bottom = (132, 146, 158), (36, 44, 56)
    elif kind in ("rain", "thunder"):
        top, bottom = (64, 78, 96), (16, 20, 30)
    else:
        top, bottom = (120, 156, 186), (22, 34, 52)
    if flash:
        top = tuple(min(255, c + 140) for c in top)
        bottom = tuple(min(255, c + 80) for c in bottom)
    return top, bottom


def hill_y(x):
    if x < 120:
        t = 1 - x / 120
        return 198 - int(26 * t * t)
    return 198 + int(4 * math.sin(x * 0.05))


def draw_ground(buf, pal, season):
    soil = pal["soil"]
    deep = pal["deep"]
    for x in range(W):
        y0 = hill_y(x)
        span = max(1, H - y0)
        for y in range(y0, H):
            u = (y - y0) / span
            color = tuple(int(soil[i] + (deep[i] - soil[i]) * u) for i in range(3))
            i = (y * W + x) * 3
            buf[i : i + 3] = bytes(color)


def draw_sun(buf, spin, bright):
    cx, cy = 176, 40
    body = 10
    ray = (255, 196, 80) if bright else (210, 180, 110)
    core = (255, 176, 48) if bright else (220, 176, 78)
    for i in range(8):
        ang = spin + i * math.tau / 8
        x0 = cx + math.cos(ang) * (body + 2)
        y0 = cy + math.sin(ang) * (body + 2)
        x1 = cx + math.cos(ang) * (body + 10)
        y1 = cy + math.sin(ang) * (body + 10)
        for s in range(12):
            u = s / 11
            disc(buf, x0 + (x1 - x0) * u, y0 + (y1 - y0) * u, 1, ray)
    disc(buf, cx, cy, body, core)


def draw_clouds(buf, shift, kind):
    color = (186, 198, 208) if kind == "cloud" else (158, 170, 182)
    if kind in ("rain", "thunder"):
        color = (88, 100, 116)
    blobs = ((36, 36, 28, 10), (108, 28, 36, 12), (186, 40, 26, 9))
    speed = 3.2 if kind == "wind" else 0.7
    for i, (x, y, rx, ry) in enumerate(blobs):
        cx = (x + shift * speed + i * 20) % 300 - 30
        for py in range(int(y - ry), int(y + ry) + 1):
            for px in range(int(cx - rx), int(cx + rx) + 1):
                if cov_ell(px, py, cx, y, rx, ry, 0.25) > 0.4:
                    plot(buf, px, py, color)


def draw_rain(buf, tick, hard):
    slant = 1.6 if hard else 0.45
    color = (186, 206, 220)
    for i in range(36):
        x = (i * 29 + tick * (4 + slant * 3)) % (W + 24) - 12
        y = (i * 47 + tick * 14) % (H + 20) - 10
        for s in range(8):
            plot(buf, x + s * slant * 0.3, y + s, color)


def draw_snow(buf, tick):
    for i in range(28):
        drift = math.sin(tick * 0.18 + i) * 6
        x = (i * 37 + tick * 0.7 + drift) % W
        y = (i * 23 + tick * 1.4) % H
        disc(buf, x, y, 2 if i % 5 == 0 else 1, (240, 246, 250))


def draw_bolt(buf):
    x, y = 198, 26
    pts = [(x, y)]
    for i in range(5):
        x += -14 if i % 2 == 0 else 12
        y += 12
        pts.append((x, y))
    for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
        n = max(1, int(max(abs(x1 - x0), abs(y1 - y0))))
        for s in range(n + 1):
            u = s / n
            disc(buf, x0 + (x1 - x0) * u, y0 + (y1 - y0) * u, 1, (248, 250, 255))


def gust(kind):
    if kind == "wind":
        return 1.8
    if kind in ("rain", "thunder"):
        return 1.15
    if kind == "snow":
        return 0.5
    return 1.0


def render(assets, kind, season, tick, flash=False):
    pal = PALETTES[season]
    buf = bytearray(W * H * 3)
    fill_sky(buf, *sky_for(kind, season, flash))
    if kind == "clear":
        draw_sun(buf, tick * 0.18, True)
    elif kind == "cloud":
        draw_clouds(buf, tick, kind)
        draw_sun(buf, tick * 0.18, False)
    elif kind == "wind":
        draw_clouds(buf, tick, kind)
    elif kind in ("rain", "thunder"):
        draw_clouds(buf, tick * 0.3, kind)
    draw_ground(buf, pal, season)
    scale = gust(kind)
    tree_base = hill_y(28)
    tw, th, _ = assets["tree"]
    blit(buf, assets["tree"], 8, tree_base - th + 6, tick * 0.08, 3 * scale)
    far = assets["far"]
    far_x = 176
    ground = hill_y(far_x + far[0] // 2)
    blit(buf, far, far_x, ground - far[1] + 24, tick * 0.22, 5 * scale)
    for kind_name, x, phase, speed in BACK:
        sprite = assets[kind_name]
        amp = (14 if kind_name == "a" else 8) * scale
        blit(buf, sprite, x, H - sprite[1] + 4, tick * speed + phase, amp)
    flower = assets["flower"]
    blit(buf, flower, 72, H - flower[1] + 2, tick * 0.26, 11 * scale)
    for kind_name, x, phase, speed in FRONT:
        sprite = assets[kind_name]
        amp = (14 if kind_name == "a" else 8) * scale
        blit(buf, sprite, x, H - sprite[1] + 8, tick * speed + phase, amp)
    if kind in ("rain", "thunder"):
        draw_rain(buf, tick, kind == "thunder")
    if kind == "thunder" and flash:
        draw_bolt(buf)
    if kind == "snow":
        draw_snow(buf, tick)
    return Image.frombytes("RGB", (W, H), bytes(buf)).resize((W * SCALE, H * SCALE), Image.Resampling.NEAREST)


def label(image, text):
    draw = ImageDraw.Draw(image)
    font = ImageFont.truetype("/System/Library/Fonts/STHeiti Light.ttc", 28, index=0)
    draw.text((16, 12), text, font=font, fill=(245, 248, 252))
    return image


def main():
    built = {name: build(name) for name in ("spring", "autumn", "winter")}
    frames = []
    stills = {}
    tick = 0
    for name, season, kind, count in CLIPS:
        for i in range(count):
            flash = kind == "thunder" and i % 8 < 2
            image = render(built[season], kind, season, tick, flash)
            frames.append(label(image, name))
            if i == count // 2 and name not in stills:
                stills[name] = image.copy()
            tick += 1
    out = Path(__file__).resolve().parents[1] / "preview" / "flower_weather.gif"
    frames[0].save(
        out,
        save_all=True,
        append_images=frames[1:],
        duration=int(1000 / FPS),
        loop=0,
        optimize=False,
    )
    tmp = Path("/tmp")
    for name, image in stills.items():
        image.save(tmp / f"flower_{name}.png")
    print(out, out.stat().st_size)


if __name__ == "__main__":
    main()
