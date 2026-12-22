#!/usr/bin/env python3
"""动图上传不能再整包申请内存。"""

from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
PAGES = [
    ROOT / "main" / "pet_http.cpp",
    ROOT / ".worktrees" / "tank-interact" / "main" / "pet_http.cpp",
]
SCENES = [
    ROOT / "main" / "firefly_scene.cpp",
    ROOT / ".worktrees" / "tank-interact" / "main" / "firefly_scene.cpp",
]


def GifPost(text: str) -> str:
    match = re.search(r"esp_err_t GifPost\(httpd_req_t\* req\) \{.*?\n\}", text, re.S)
    if match is None:
        raise SystemExit("找不到 GifPost")
    return match.group(0)


def CheckPage(path: Path) -> list[str]:
    fails = []
    body = GifPost(path.read_text())
    if "malloc" in body:
        fails.append(f"{path}: GifPost 仍在整包申请内存")
    if "firefly_store_begin" not in body or "firefly_store_write" not in body:
        fails.append(f"{path}: GifPost 没有按小块写入")
    if "firefly_commit_upload" in body:
        fails.append(f"{path}: GifPost 仍走整包提交")
    return fails


def CheckScene(path: Path) -> list[str]:
    fails = []
    text = path.read_text()
    if "xTaskCreate" in text or "gif_wr" in text:
        fails.append(f"{path}: 写闪存仍另开任务")
    if "firefly_store_begin" not in text:
        fails.append(f"{path}: 缺少流式写入接口")
    return fails


def main() -> int:
    fails = []
    for path in PAGES:
        if not path.exists():
            fails.append(f"缺少 {path}")
            continue
        fails.extend(CheckPage(path))
    for path in SCENES:
        if not path.exists():
            fails.append(f"缺少 {path}")
            continue
        fails.extend(CheckScene(path))
    if fails:
        print("\n".join(fails))
        return 1
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
