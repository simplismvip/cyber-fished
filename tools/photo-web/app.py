#!/usr/bin/env python3
"""像素照片工具：裁切预览 + 设备短码传图。"""

from __future__ import annotations

import base64
from pathlib import Path
from typing import Optional

from fastapi import FastAPI, File, Form, HTTPException, Request, UploadFile
from fastapi.responses import FileResponse, Response
from pydantic import BaseModel, Field

from convert import DEFAULT_SIZE, load_image, pack_bin, pack_header, pixels_rgb565, preview_png
import device_session as sessions

ROOT = Path(__file__).resolve().parent
STATIC = ROOT / "static"

app = FastAPI(title="fished photo", docs_url="/docs")


class DownloadBinBody(BaseModel):
    bin_b64: str = Field(min_length=1)


class StartSessionBody(BaseModel):
    device_id: str = Field(min_length=1, max_length=64)


class SendBody(BaseModel):
    code: str = Field(min_length=4, max_length=8)
    bin_b64: str = Field(min_length=1)


@app.get("/")
def index() -> FileResponse:
    return FileResponse(STATIC / "index.html")


@app.post("/api/convert")
async def api_convert(
    file: UploadFile = File(...),
    size: int = Form(DEFAULT_SIZE),
    gain: float = Form(1.1),
    crop_x: Optional[int] = Form(None),
    crop_y: Optional[int] = Form(None),
    crop_w: Optional[int] = Form(None),
) -> dict:
    if not file.filename:
        raise HTTPException(status_code=400, detail="空文件")

    size = max(32, min(240, int(size)))
    gain = max(0.5, min(2.0, float(gain)))

    data = await file.read()
    if not data:
        raise HTTPException(status_code=400, detail="读不到图片数据")

    crop_box = None
    if crop_x is not None and crop_y is not None and crop_w is not None and crop_w > 0:
        crop_box = (crop_x, crop_y, crop_x + crop_w, crop_y + crop_w)

    try:
        im = load_image(data, size=size, gain=gain, crop_box=crop_box)
    except Exception as exc:  # noqa: BLE001
        raise HTTPException(status_code=400, detail=f"图片打不开：{exc}") from exc

    pixels = pixels_rgb565(im)
    blob = pack_bin(pixels, im.width, im.height)
    png = preview_png(im)

    return {
        "width": im.width,
        "height": im.height,
        "bytes": len(blob),
        "payload": len(pixels) * 2,
        "preview": "data:image/png;base64," + base64.b64encode(png).decode("ascii"),
        "bin_b64": base64.b64encode(blob).decode("ascii"),
        "header": pack_header(pixels, im.width, im.height, name="photo"),
    }


@app.post("/api/download.bin")
def download_bin(body: DownloadBinBody) -> Response:
    try:
        raw = base64.b64decode(body.bin_b64)
    except Exception as exc:  # noqa: BLE001
        raise HTTPException(status_code=400, detail="二进制数据无效") from exc
    return Response(
        content=raw,
        media_type="application/octet-stream",
        headers={"Content-Disposition": 'attachment; filename="photo.ph24"'},
    )


@app.post("/api/device/session")
def device_start(body: StartSessionBody) -> dict:
    session = sessions.create_session(body.device_id.strip())
    return {"code": session.code, "ttl": sessions.TTL_SEC, "status": session.status}


@app.get("/api/device/session/{code}")
def device_status(code: str, request: Request) -> dict:
    code = code.strip()
    agent = (request.headers.get("user-agent") or "").lower()
    # 板子轮询时刷新 last_seen
    if "esp32" in agent or request.headers.get("x-fished-device"):
        session = sessions.touch(code)
        if session is None:
            return {"ok": False, "status": "offline", "message": "会话结束"}
        payload = {
            "ok": True,
            "status": session.status,
            "message": session.status,
            "code": code,
            "has_image": session.image is not None,
        }
        return payload
    return sessions.public_status(code)


@app.get("/api/device/session/{code}/image")
def device_image(code: str) -> Response:
    # 非破坏性读取：设备下载中断可以重试，拿到并校验通过后由设备调 /close 收尾。
    blob = sessions.peek_image(code.strip())
    if blob is None:
        raise HTTPException(status_code=404, detail="没有可下载的图片")
    return Response(content=blob, media_type="application/octet-stream")


@app.post("/api/device/session/{code}/close")
def device_close(code: str) -> dict:
    sessions.mark_image_done(code.strip())
    sessions.close_session(code.strip())
    return {"ok": True}


@app.post("/api/device/send")
def device_send(body: SendBody) -> dict:
    try:
        raw = base64.b64decode(body.bin_b64)
    except Exception as exc:  # noqa: BLE001
        raise HTTPException(status_code=400, detail="二进制无效") from exc
    err = sessions.upload_image(body.code.strip(), raw)
    if err:
        raise HTTPException(status_code=400, detail=err)
    return {"ok": True, "message": "已交给设备，等待接收"}


@app.get("/style.css")
def style_css() -> FileResponse:
    return FileResponse(STATIC / "style.css", media_type="text/css")


@app.get("/app.js")
def app_js() -> FileResponse:
    return FileResponse(STATIC / "app.js", media_type="application/javascript")


if __name__ == "__main__":
    import uvicorn

    # 0.0.0.0 方便局域网里的 ESP 访问；部署时同样由反代暴露公网
    uvicorn.run("app:app", host="0.0.0.0", port=8765, reload=True)
