"""设备传图会话：短码绑定、状态、暂存 PH24。"""

from __future__ import annotations

import secrets
import threading
import time
from dataclasses import dataclass, field
from typing import Dict, Optional

from convert import MAGIC

TTL_SEC = 120
# 设备轮询间隔 5 秒、单次 HTTP 超时 8 秒，最坏一轮约 13 秒；留 20 秒窗口。
DEVICE_ONLINE_SEC = 20


@dataclass
class Session:
    code: str
    device_id: str
    created: float
    status: str = "waiting"  # waiting | ready | done | expired
    image: Optional[bytes] = None
    last_seen: float = field(default_factory=time.time)


_lock = threading.Lock()
_sessions: Dict[str, Session] = {}


def _purge_locked(now: float) -> None:
    dead = [c for c, s in _sessions.items() if now - s.created > TTL_SEC or s.status == "expired"]
    for c in dead:
        _sessions.pop(c, None)


def create_session(device_id: str) -> Session:
    now = time.time()
    with _lock:
        _purge_locked(now)
        # 同一设备只保留最新会话
        for c, s in list(_sessions.items()):
            if s.device_id == device_id:
                _sessions.pop(c, None)
        code = f"{secrets.randbelow(1_000_000):06d}"
        while code in _sessions:
            code = f"{secrets.randbelow(1_000_000):06d}"
        session = Session(code=code, device_id=device_id, created=now, last_seen=now)
        _sessions[code] = session
        return session


def touch(code: str) -> Optional[Session]:
    now = time.time()
    with _lock:
        _purge_locked(now)
        session = _sessions.get(code)
        if session is None:
            return None
        if now - session.created > TTL_SEC:
            session.status = "expired"
            _sessions.pop(code, None)
            return None
        session.last_seen = now
        return session


def get_session(code: str) -> Optional[Session]:
    now = time.time()
    with _lock:
        _purge_locked(now)
        session = _sessions.get(code)
        if session is None:
            return None
        if now - session.created > TTL_SEC:
            _sessions.pop(code, None)
            return None
        # 设备超过 DEVICE_ONLINE_SEC 没轮询，对网页视为离线
        return session


def upload_image(code: str, blob: bytes) -> Optional[str]:
    if len(blob) < 12 or blob[:4] != MAGIC:
        return "不是有效的 PH24 文件"
    now = time.time()
    with _lock:
        _purge_locked(now)
        session = _sessions.get(code)
        if session is None:
            return "设备不在线或短码无效"
        if now - session.created > TTL_SEC:
            _sessions.pop(code, None)
            return "会话已超时，请在板子上重新长按"
        if now - session.last_seen > DEVICE_ONLINE_SEC:
            return "设备似乎已离开，请重新长按后再发"
        if session.status not in ("waiting", "ready"):
            return "当前不可上传"
        session.image = blob
        session.status = "ready"
        return None


def peek_image(code: str) -> Optional[bytes]:
    """只读取，不清空。

    原来的 take_image() 是破坏性读取：取走的同时把 blob 清掉、会话置 done。
    设备在下载途中断线时 blob 就没了，重试只会拿到 404，整个会话作废。
    现在设备下载失败可以重试，拿到并校验通过后由设备显式调 /close 收尾。
    """
    with _lock:
        session = _sessions.get(code)
        if session is None or session.image is None:
            return None
        return session.image


def mark_image_done(code: str) -> None:
    with _lock:
        session = _sessions.get(code)
        if session is not None and session.image is not None:
            session.image = None
            session.status = "done"


def close_session(code: str) -> None:
    with _lock:
        _sessions.pop(code, None)


def public_status(code: str) -> dict:
    session = get_session(code)
    if session is None:
        return {"ok": False, "status": "offline", "message": "离线"}
    age = time.time() - session.last_seen
    online = age <= DEVICE_ONLINE_SEC
    if not online and session.status == "waiting":
        return {"ok": True, "status": "offline", "message": "设备未在等待", "code": code}
    label = {
        "waiting": "等待传图",
        "ready": "接收中",
        "done": "完成",
        "expired": "已超时",
    }.get(session.status, session.status)
    return {
        "ok": True,
        "status": session.status if online or session.status == "ready" else "offline",
        "message": label if online or session.status == "ready" else "离线",
        "code": code,
        "ttl": max(0, int(TTL_SEC - (time.time() - session.created))),
    }
