(() => {
  const fileInput = document.getElementById("file");
  const drop = document.getElementById("drop");
  const cropTools = document.getElementById("cropTools");
  const cropper = document.getElementById("cropper");
  const cropViewport = document.getElementById("cropViewport");
  const cropMedia = document.getElementById("cropMedia");
  const cropImg = document.getElementById("cropImg");
  const cropFrame = document.getElementById("cropFrame");
  const sizeEl = document.getElementById("size");
  const gainEl = document.getElementById("gain");
  const gainVal = document.getElementById("gainVal");
  const convertBtn = document.getElementById("convert");
  const reuploadBtn = document.getElementById("reupload");
  const screenEmpty = document.getElementById("screenEmpty");
  const canvas = document.getElementById("crt");
  const meta = document.getElementById("meta");
  const dlBin = document.getElementById("dlBin");
  const deviceCodeEl = document.getElementById("deviceCode");
  const deviceStatusEl = document.getElementById("deviceStatus");
  const deviceDot = document.getElementById("deviceDot");
  const sendDeviceBtn = document.getElementById("sendDevice");
  const ctx = canvas.getContext("2d", { willReadFrequently: true });

  let file = null;
  let result = null;
  let deviceOnline = false;
  let previewImg = null;
  let bandPos = -80;
  let raf = 0;
  let natural = { w: 0, h: 0 };
  /** crop in source image pixels */
  let crop = { x: 0, y: 0, s: 0 };
  let drag = null;
  let objectUrl = "";

  gainEl.addEventListener("input", () => {
    gainVal.textContent = Number(gainEl.value).toFixed(2);
  });

  function fit() {
    const cw = cropViewport.clientWidth;
    const ch = cropViewport.clientHeight;
    if (!natural.w || !cw || !ch) {
      return { left: 0, top: 0, dw: 0, dh: 0, scale: 1 };
    }
    const scale = Math.min(cw / natural.w, ch / natural.h);
    const dw = natural.w * scale;
    const dh = natural.h * scale;
    return {
      left: (cw - dw) / 2,
      top: (ch - dh) / 2,
      dw,
      dh,
      scale,
    };
  }

  function renderCropUI() {
    if (!natural.w || cropper.hidden) return;
    const f = fit();
    cropImg.style.left = `${f.left}px`;
    cropImg.style.top = `${f.top}px`;
    cropImg.style.width = `${f.dw}px`;
    cropImg.style.height = `${f.dh}px`;

    cropFrame.style.left = `${f.left + crop.x * f.scale}px`;
    cropFrame.style.top = `${f.top + crop.y * f.scale}px`;
    cropFrame.style.width = `${crop.s * f.scale}px`;
    cropFrame.style.height = `${crop.s * f.scale}px`;
  }

  function centerCrop() {
    const side = Math.min(natural.w, natural.h);
    crop = {
      x: Math.floor((natural.w - side) / 2),
      y: Math.floor((natural.h - side) / 2),
      s: side,
    };
    renderCropUI();
  }

  function clampCrop() {
    crop.s = Math.max(32, Math.min(Math.floor(crop.s), natural.w, natural.h));
    crop.x = Math.max(0, Math.min(Math.floor(crop.x), natural.w - crop.s));
    crop.y = Math.max(0, Math.min(Math.floor(crop.y), natural.h - crop.s));
  }

  function setExportReady(ready) {
    dlBin.disabled = !ready;
    refreshSendBtn();
  }

  function refreshSendBtn() {
    sendDeviceBtn.disabled = !(result && deviceOnline);
  }

  function setDeviceUi(status, message) {
    deviceDot.dataset.state = status || "offline";
    deviceStatusEl.textContent = message || "离线";
    deviceOnline = status === "waiting" || status === "ready";
    refreshSendBtn();
  }

  async function pollDevice() {
    const code = (deviceCodeEl.value || "").replace(/\D/g, "").slice(0, 6);
    if (code.length !== 6) {
      setDeviceUi("offline", "输入 6 位短码");
      return;
    }
    try {
      const res = await fetch(`/api/device/session/${code}`);
      const data = await res.json();
      setDeviceUi(data.status || "offline", data.message || "离线");
    } catch (_) {
      setDeviceUi("offline", "无法连接服务器");
    }
  }

  deviceCodeEl.value = localStorage.getItem("fished_device_code") || "";
  deviceCodeEl.addEventListener("input", () => {
    const code = deviceCodeEl.value.replace(/\D/g, "").slice(0, 6);
    deviceCodeEl.value = code;
    localStorage.setItem("fished_device_code", code);
    pollDevice();
  });
  setInterval(pollDevice, 1500);
  pollDevice();

  sendDeviceBtn.addEventListener("click", async () => {
    if (!result) return;
    const code = (deviceCodeEl.value || "").replace(/\D/g, "");
    if (code.length !== 6) {
      alert("请先输入板子上的 6 位短码");
      return;
    }
    sendDeviceBtn.disabled = true;
    sendDeviceBtn.textContent = "发送中…";
    try {
      const res = await fetch("/api/device/send", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ code, bin_b64: result.bin_b64 }),
      });
      const data = await res.json().catch(() => ({}));
      if (!res.ok) throw new Error(data.detail || "发送失败");
      setDeviceUi("ready", data.message || "已发送，等待板子接收");
    } catch (err) {
      alert(err.message || String(err));
    } finally {
      sendDeviceBtn.textContent = "发送到设备";
      refreshSendBtn();
      pollDevice();
    }
  });

  function resetPreview() {
    result = null;
    setExportReady(false);
    meta.textContent = "240 × 240 CRT";
    screenEmpty.classList.remove("hide");
    cancelAnimationFrame(raf);
    ctx.clearRect(0, 0, canvas.width, canvas.height);
  }

  function showCropper(nextFile) {
    file = nextFile;
    resetPreview();
    if (objectUrl) URL.revokeObjectURL(objectUrl);
    objectUrl = URL.createObjectURL(nextFile);

    cropImg.onload = () => {
      natural = { w: cropImg.naturalWidth, h: cropImg.naturalHeight };
      drop.hidden = true;
      cropper.hidden = false;
      cropTools.hidden = false;
      convertBtn.disabled = false;
      centerCrop();
      requestAnimationFrame(renderCropUI);
    };
    cropImg.src = objectUrl;
  }

  drop.addEventListener("click", () => fileInput.click());
  reuploadBtn.addEventListener("click", () => fileInput.click());
  fileInput.addEventListener("change", () => {
    if (fileInput.files?.[0]) showCropper(fileInput.files[0]);
  });

  ["dragenter", "dragover"].forEach((name) => {
    drop.addEventListener(name, (e) => {
      e.preventDefault();
      drop.classList.add("drag");
    });
  });
  ["dragleave", "drop"].forEach((name) => {
    drop.addEventListener(name, (e) => {
      e.preventDefault();
      drop.classList.remove("drag");
    });
  });
  drop.addEventListener("drop", (e) => {
    const next = e.dataTransfer?.files?.[0];
    if (next) showCropper(next);
  });

  window.addEventListener("resize", () => renderCropUI());
  if (window.ResizeObserver) {
    new ResizeObserver(() => renderCropUI()).observe(cropViewport);
  }

  function pointerInViewport(e) {
    const rect = cropViewport.getBoundingClientRect();
    const pt = e.touches ? e.touches[0] : e;
    return { x: pt.clientX - rect.left, y: pt.clientY - rect.top };
  }

  function onPointerDown(e) {
    if (!natural.w) return;
    e.preventDefault();
    const knob = e.target?.dataset?.k || null;
    const p = pointerInViewport(e);
    drag = {
      knob,
      start: p,
      origin: { ...crop },
      fit: fit(),
    };
  }

  function onPointerMove(e) {
    if (!drag) return;
    e.preventDefault();
    const p = pointerInViewport(e);
    const dx = (p.x - drag.start.x) / drag.fit.scale;
    const dy = (p.y - drag.start.y) / drag.fit.scale;
    const o = drag.origin;

    if (!drag.knob) {
      crop.x = o.x + dx;
      crop.y = o.y + dy;
    } else {
      const delta = Math.abs(dx) > Math.abs(dy) ? dx : dy;
      let nx = o.x;
      let ny = o.y;
      let ns = o.s;
      if (drag.knob === "br") {
        ns = o.s + delta;
      } else if (drag.knob === "tl") {
        ns = o.s - delta;
        nx = o.x + (o.s - ns);
        ny = o.y + (o.s - ns);
      } else if (drag.knob === "tr") {
        ns = o.s + (Math.abs(dx) > Math.abs(dy) ? dx : -dy);
        ny = o.y + (o.s - ns);
      } else if (drag.knob === "bl") {
        ns = o.s + (Math.abs(dx) > Math.abs(dy) ? -dx : dy);
        nx = o.x + (o.s - ns);
      }
      crop = { x: nx, y: ny, s: ns };
    }
    clampCrop();
    renderCropUI();
  }

  function onPointerUp() {
    drag = null;
  }

  cropFrame.addEventListener("mousedown", onPointerDown);
  cropFrame.addEventListener("touchstart", onPointerDown, { passive: false });
  window.addEventListener("mousemove", onPointerMove, { passive: false });
  window.addEventListener("touchmove", onPointerMove, { passive: false });
  window.addEventListener("mouseup", onPointerUp);
  window.addEventListener("touchend", onPointerUp);

  function dim565(c, k) {
    const r = (c >> 11) & 0x1f;
    const g = (c >> 5) & 0x3f;
    const b = c & 0x1f;
    return (
      ((Math.floor((r * k) / 255) << 11) |
        (Math.floor((g * k) / 255) << 5) |
        Math.floor((b * k) / 255)) >>>
      0
    );
  }

  function rgbFrom565(c) {
    return [
      (((c >> 11) & 0x1f) * 255) / 31,
      (((c >> 5) & 0x3f) * 255) / 63,
      ((c & 0x1f) * 255) / 31,
    ];
  }

  function drawCrtFrame() {
    if (!previewImg) return;
    const SCR = 240;
    const SCAN = 60;
    const src = document.createElement("canvas");
    src.width = previewImg.naturalWidth;
    src.height = previewImg.naturalHeight;
    const sctx = src.getContext("2d");
    sctx.drawImage(previewImg, 0, 0);
    const srcData = sctx.getImageData(0, 0, src.width, src.height).data;
    const scale = SCR / src.width;
    const out = ctx.createImageData(SCR, SCR);

    for (let y = 0; y < SCR; y++) {
      let m = y & 1 ? 255 - Math.floor((SCAN * 218) / 255) : 255;
      const d = Math.abs(y - bandPos);
      if (d < 70) m += Math.floor(((70 - d) * 41) / 70);
      const e = y < SCR / 2 ? y : SCR - 1 - y;
      if (e < 18) m = Math.floor((m * (90 + e * 9)) / 240);
      m = Math.max(0, Math.min(255, m));
      const sy = Math.min(src.height - 1, Math.floor(y / scale));
      for (let x = 0; x < SCR; x++) {
        const sx = Math.min(src.width - 1, Math.floor(x / scale));
        const i = (sy * src.width + sx) * 4;
        const c565 =
          ((srcData[i] & 0xf8) << 8) | ((srcData[i + 1] & 0xfc) << 3) | (srcData[i + 2] >> 3);
        const [r, g, b] = rgbFrom565(dim565(c565, m));
        const o = (y * SCR + x) * 4;
        out.data[o] = r;
        out.data[o + 1] = g;
        out.data[o + 2] = b;
        out.data[o + 3] = 255;
      }
    }
    ctx.putImageData(out, 0, 0);
    bandPos += 2;
    if (bandPos > SCR + 80) bandPos = -80;
    raf = requestAnimationFrame(drawCrtFrame);
  }

  function startPreview(dataUrl) {
    cancelAnimationFrame(raf);
    previewImg = new Image();
    previewImg.onload = () => {
      bandPos = -80;
      screenEmpty.classList.add("hide");
      drawCrtFrame();
    };
    previewImg.src = dataUrl;
  }

  async function convert() {
    if (!file || !natural.w) return;
    convertBtn.disabled = true;
    convertBtn.textContent = "生成中…";
    try {
      clampCrop();
      const fd = new FormData();
      fd.append("file", file);
      fd.append("size", sizeEl.value);
      fd.append("gain", gainEl.value);
      fd.append("crop_x", String(crop.x));
      fd.append("crop_y", String(crop.y));
      fd.append("crop_w", String(crop.s));
      const res = await fetch("/api/convert", { method: "POST", body: fd });
      const data = await res.json();
      if (!res.ok) throw new Error(data.detail || data.error || "转换失败");
      result = data;
      setExportReady(true);
      meta.textContent = `${data.width}×${data.height} · ${data.bytes} B`;
      startPreview(data.preview);
    } catch (err) {
      alert(err.message || String(err));
    } finally {
      convertBtn.disabled = !file;
      convertBtn.textContent = "生成预览";
    }
  }

  convertBtn.addEventListener("click", convert);

  async function download(path, body, name) {
    const res = await fetch(path, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(body),
    });
    if (!res.ok) {
      const data = await res.json().catch(() => ({}));
      throw new Error(data.detail || data.error || "下载失败");
    }
    const blob = await res.blob();
    const url = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = url;
    a.download = name;
    a.click();
    URL.revokeObjectURL(url);
  }

  dlBin.addEventListener("click", async () => {
    if (!result) return;
    try {
      await download("/api/download.bin", { bin_b64: result.bin_b64 }, "photo.ph24");
    } catch (err) {
      alert(err.message || String(err));
    }
  });

})();
