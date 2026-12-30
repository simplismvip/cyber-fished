import { ESPLoader, Transport } from "./vendor/esptool-js.bundle.js";

const listEl = document.getElementById("firmwareList");
const statusEl = document.getElementById("status");
const logEl = document.getElementById("log");
const progressWrap = document.getElementById("progressWrap");
const progressBar = document.getElementById("progressBar");
const flowEl = document.getElementById("flow");
const flowOrder = ["port", "download", "write", "boot"];

let firmwares = [];
let flashing = false;

function setStatus(text) {
  statusEl.textContent = text;
}

function appendLog(text) {
  logEl.hidden = false;
  logEl.textContent += text;
  logEl.scrollTop = logEl.scrollHeight;
}

function setProgress(ratio) {
  progressWrap.hidden = false;
  const pct = Math.max(0, Math.min(100, Math.round(ratio * 100)));
  progressBar.style.width = pct + "%";
}

function formatSize(bytes) {
  if (bytes < 1024) return bytes + " B";
  if (bytes < 1024 * 1024) return (bytes / 1024).toFixed(1) + " KB";
  return (bytes / (1024 * 1024)).toFixed(2) + " MB";
}

function setListDisabled(disabled) {
  for (const button of listEl.querySelectorAll("button")) {
    button.disabled = disabled;
  }
}

async function loadParts(firmware, onProgress) {
  const lengths = [];
  for (const part of firmware.parts) {
    const head = await fetch(part.path, { method: "HEAD", cache: "no-store" });
    if (!head.ok) {
      throw new Error("找不到固件文件 " + part.path);
    }
    lengths.push(Number(head.headers.get("Content-Length") || 0));
  }
  const total = lengths.reduce((sum, size) => sum + size, 0) || 1;
  const files = [];
  let done = 0;
  for (let index = 0; index < firmware.parts.length; index += 1) {
    const part = firmware.parts[index];
    const response = await fetch(part.path, { cache: "no-store" });
    if (!response.ok || !response.body) {
      throw new Error("找不到固件文件 " + part.path);
    }
    const reader = response.body.getReader();
    const chunks = [];
    let received = 0;
    while (true) {
      const chunk = await reader.read();
      if (chunk.done) break;
      chunks.push(chunk.value);
      received += chunk.value.length;
      onProgress((done + received) / total, index, firmware.parts.length);
    }
    const data = new Uint8Array(received);
    let offset = 0;
    for (const chunk of chunks) {
      data.set(chunk, offset);
      offset += chunk.length;
    }
    done += received;
    files.push({ data, address: part.address });
  }
  onProgress(1, firmware.parts.length - 1, firmware.parts.length);
  return files;
}

function setFlow(active) {
  flowEl.hidden = false;
  const activeIndex = flowOrder.indexOf(active);
  for (const item of flowEl.querySelectorAll("li")) {
    const index = flowOrder.indexOf(item.dataset.step);
    item.className = index < activeIndex ? "done" : index === activeIndex ? "active" : "";
  }
}

function finishFlow() {
  flowEl.hidden = false;
  for (const item of flowEl.querySelectorAll("li")) {
    item.className = "done";
  }
}

async function firmwareSize(firmware) {
  let total = 0;
  for (const part of firmware.parts) {
    const response = await fetch(part.path, { method: "HEAD" });
    if (!response.ok) {
      throw new Error("找不到固件文件 " + part.path);
    }
    total += Number(response.headers.get("Content-Length") || 0);
  }
  return total;
}

async function bootApp(loader, transport) {
  // ESP32-C3 走芯片自带的 USB-Serial/JTAG。普通 RTS 复位只重启内核，
  // 不会重新采样启动脚，板子会停在下载模式，屏幕就不亮。
  // 这里按 esptool 的 watchdog-reset 做一次整机复位，让它从 Flash 启动。
  try {
    await transport.setDTR(false);
    await transport.setRTS(false);
  } catch (error) {
    appendLog("释放复位脚时出错，继续尝试看门狗复位。\n");
  }

  const rtc = 0x60008000;
  await loader.writeReg(rtc + 0x00a8, 0x50d83aa1);
  await loader.writeReg(rtc + 0x0094, 2000);
  await loader.writeReg(rtc + 0x0090, (1 << 31) | (5 << 28) | (1 << 8) | 2);
  await loader.writeReg(rtc + 0x00a8, 0);
  await new Promise((resolve) => setTimeout(resolve, 600));
}

function browserReady() {
  if (!window.isSecureContext) {
    return "请用 https 打开这个页面，或在本机用 localhost 打开。";
  }
  if (!navigator.serial) {
    return "当前浏览器不能刷机。请改用电脑上的 Chrome 或 Edge。";
  }
  return "";
}

function renderList() {
  listEl.innerHTML = "";
  if (!firmwares.length) {
    listEl.innerHTML = "<p class=\"status\">现在没有可刷的固件。</p>";
    return;
  }

  for (const firmware of firmwares) {
    const button = document.createElement("button");
    button.type = "button";
    button.className = "firmware-card";
    button.dataset.id = firmware.id;
    button.innerHTML =
      "<span class=\"firmware-main\">" +
        "<strong>" + firmware.name + "</strong>" +
        "<em>" + firmware.chip + " · " + firmware.version +
          (firmware.sizeText ? " · " + firmware.sizeText : "") + "</em>" +
        "<span>" + firmware.summary + "</span>" +
      "</span>" +
      "<span class=\"firmware-action\">点击刷写</span>";
    button.addEventListener("click", () => flash(firmware));
    listEl.appendChild(button);
  }
}

async function loadCatalog() {
  const response = await fetch("./firmware/list.json");
  if (!response.ok) {
    throw new Error("找不到固件列表 firmware/list.json");
  }
  const data = await response.json();
  firmwares = Array.isArray(data.firmwares) ? data.firmwares : [];
  for (const firmware of firmwares) {
    try {
      firmware.sizeText = formatSize(await firmwareSize(firmware));
    } catch (error) {
      firmware.sizeText = "文件缺失";
    }
  }
  renderList();
}

async function flash(firmware) {
  const blocked = browserReady();
  if (blocked) {
    setStatus(blocked);
    return;
  }
  if (flashing) return;

  const ok = window.confirm(
    "刷写会清空摆件上的全部数据，包括已保存的 Wi-Fi、上传的图片和动图，然后写入「" +
      firmware.name +
      "」。这相当于重装系统。确定继续吗？"
  );
  if (!ok) {
    setStatus("已取消刷机。");
    return;
  }

  flashing = true;
  setListDisabled(true);
  logEl.textContent = "";
  setProgress(0);
  setFlow("port");
  setStatus("请在弹出的列表里选择摆件的串口。");

  let transport = null;
  try {
    const port = await navigator.serial.requestPort();
    setFlow("download");
    setStatus("串口已选好，正在下载 " + firmware.name + "。");
    const fileArray = await loadParts(firmware, (ratio) => {
      setProgress(ratio);
      setStatus("正在下载固件，" + Math.round(ratio * 100) + "%");
    });
    transport = new Transport(port, false);

    const loader = new ESPLoader({
      transport,
      baudrate: 460800,
      terminal: {
        clean() {
          logEl.textContent = "";
        },
        writeLine(data) {
          appendLog(data + "\n");
        },
        write(data) {
          appendLog(data);
        },
      },
    });

    setFlow("write");
    setProgress(0);
    setStatus("正在连接板子…");
    await loader.main();
    const chip = loader.chip && loader.chip.CHIP_NAME;
    if (chip !== "ESP32-C3") {
      throw new Error("连上的不是 ESP32-C3，已停止刷机。当前芯片：" + (chip || "未知"));
    }

    if (!loader.IS_STUB) {
      throw new Error("板子没有进入可清空的刷机模式。请拔掉 USB 再插上后重试。");
    }

    setStatus("正在清空闪存并写入 " + firmware.name + "，请不要拔线。清空大约需要十几秒。");
    await loader.writeFlash({
      fileArray,
      flashMode: "dio",
      flashFreq: "80m",
      flashSize: "4MB",
      eraseAll: true,
      compress: true,
      reportProgress(fileIndex, written, total) {
        const done = fileArray
          .slice(0, fileIndex)
          .reduce((sum, file) => sum + file.data.length, 0);
        const all = fileArray.reduce((sum, file) => sum + file.data.length, 0);
        setProgress((done + written) / all);
        setStatus("正在写入第 " + (fileIndex + 1) + " 个文件，" + Math.round((written / total) * 100) + "%");
      },
    });

    setFlow("boot");
    setProgress(1);
    setStatus("固件已写入，正在重启板子…");
    await bootApp(loader, transport);
    finishFlow();
    setStatus(firmware.name + " 已重装完成。屏幕会回到鱼缸，Wi-Fi 和上传的图片都已清空。需要联网时，任意画面长按 BOOT 重新配网。如果屏幕没亮，拔掉 USB 再插上。");
  } catch (error) {
    const message = error && error.message ? error.message : String(error);
    if (message.includes("No port selected") || message.includes("cancel")) {
      setStatus("没有选择串口，刷机已取消。");
    } else {
      setStatus("刷机失败：" + message);
    }
    appendLog("\n" + message + "\n");
  } finally {
    if (transport) {
      try {
        await transport.disconnect();
      } catch (error) {
        appendLog("关闭串口时出错。\n");
      }
    }
    flashing = false;
    setListDisabled(false);
  }
}

async function start() {
  const blocked = browserReady();
  try {
    await loadCatalog();
  } catch (error) {
    listEl.innerHTML = "";
    setStatus(error && error.message ? error.message : String(error));
    return;
  }
  if (blocked) {
    setStatus(blocked);
    setListDisabled(true);
    return;
  }
  setStatus("点选一个固件开始重装。刷写会清空 Wi-Fi、图片和动图。");
}

start();
