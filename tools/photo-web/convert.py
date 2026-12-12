"""照片 → 120x120 RGB565，与板子显示一致。"""

from __future__ import annotations

import struct
import zlib
from io import BytesIO
from typing import Optional, Tuple

from PIL import Image, ImageEnhance

MAGIC = b"PH24"
DEFAULT_SIZE = 120


def load_image(
    data: bytes,
    size: int = DEFAULT_SIZE,
    gain: float = 1.1,
    crop_box: Optional[Tuple[int, int, int, int]] = None,
) -> Image.Image:
    """crop_box 为原图像素 (left, top, right, bottom)；为空则居中裁方。"""
    im = Image.open(BytesIO(data)).convert("RGB")
    w, h = im.size
    if crop_box is not None:
        left, top, right, bottom = crop_box
        left = max(0, min(w - 1, left))
        top = max(0, min(h - 1, top))
        right = max(left + 1, min(w, right))
        bottom = max(top + 1, min(h, bottom))
        side = min(right - left, bottom - top)
        im = im.crop((left, top, left + side, top + side))
    else:
        side = min(w, h)
        left = (w - side) // 2
        top = (h - side) // 2
        im = im.crop((left, top, left + side, top + side))
    im = im.resize((size, size), Image.LANCZOS)
    if gain != 1.0:
        im = ImageEnhance.Contrast(im).enhance(gain)
        im = ImageEnhance.Color(im).enhance(gain)
    return im


def to565(r: int, g: int, b: int) -> int:
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def pixels_rgb565(im: Image.Image) -> list[int]:
    w, h = im.size
    return [to565(*im.getpixel((x, y))) for y in range(h) for x in range(w)]


def pack_bin(pixels: list[int], width: int, height: int) -> bytes:
    """PH24 包：magic + w/h + crc32(pixels) + RGB565 LE 像素。"""
    raw = b"".join(struct.pack("<H", p) for p in pixels)
    crc = zlib.crc32(raw) & 0xFFFFFFFF
    header = MAGIC + struct.pack("<HHI", width, height, crc)
    return header + raw


def pack_header(pixels: list[int], width: int, height: int, name: str = "photo") -> str:
    body = []
    for i in range(0, len(pixels), 12):
        row = ", ".join(f"0x{v:04X}" for v in pixels[i : i + 12])
        body.append(f"    {row},")
    upper = name.upper()
    lines = [
        f"/* {width}x{height} RGB565，占 {width * height * 2} 字节 */",
        "#pragma once",
        "#include <stdint.h>",
        "",
        f"#define {upper}_W {width}",
        f"#define {upper}_H {height}",
        "",
        f"const uint16_t {name}[{width * height}] = {{",
        "\n".join(body).rstrip(","),
        "};",
        "",
    ]
    return "\n".join(lines)


def preview_png(im: Image.Image) -> bytes:
    buf = BytesIO()
    im.save(buf, format="PNG")
    return buf.getvalue()
