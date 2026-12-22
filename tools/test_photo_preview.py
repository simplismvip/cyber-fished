#!/usr/bin/env python3
"""照片预览换图时，透明处不能留下上一张。"""

from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
PAGES = [
    ROOT / "main" / "pet_http.cpp",
    ROOT / ".worktrees" / "tank-interact" / "main" / "pet_http.cpp",
]


def PreviewFn(text: str) -> str:
    match = re.search(r"function phPreview\(\)\{.*?return d\}", text, re.S)
    if match is None:
        raise SystemExit("找不到 phPreview")
    return match.group(0)


def Check(path: Path) -> list[str]:
    fails = []
    body = PreviewFn(path.read_text())
    draw = body.find("g.drawImage(phImg")
    if draw < 0:
        fails.append(f"{path}: phPreview 没有画裁切图")
        return fails
    before = body[:draw]
    filled = ("fillRect(0,0,120,120)" in before) or ("fillRect(0, 0, 120, 120)" in before)
    if not filled:
        fails.append(f"{path}: 画新图前没有铺满预览画布")
    if "p[i+3]=255" not in body and "p[i+3] = 255" not in body:
        fails.append(f"{path}: 预览像素没有写成不透明")
    return fails


def main() -> int:
    fails = []
    for path in PAGES:
        if not path.exists():
            fails.append(f"缺少 {path}")
            continue
        fails.extend(Check(path))
    if fails:
        print("\n".join(fails))
        return 1
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
