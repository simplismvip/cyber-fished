# SoftAP 配网场景 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 增加「配网」场景：长按开启 SoftAP 网页配网，凭证存 NVS，成功后软重启；照片服务器写死为 `https://blog.utilz.top`。

**Architecture:** NVS 存 SSID/密码；`wifi_time` 负责 STA 启动与 SNTP；新建 `wifi_provision` 负责 SoftAP + 极简 HTTP 表单；新建 `provision_scene` 画状态；`main` 将场景数扩到 17，长按/短按按设计分流。

**Tech Stack:** ESP-IDF 5.5、esp_wifi SoftAP、esp_http_server、nvs_flash、现有 display/font。

**Spec:** `docs/superpowers/specs/2026-12-12-wifi-provision-design.md`

---

## File map

| File | Role |
|------|------|
| `main/wifi_config.h` | 写死 `FISH_PHOTO_SERVER`；去掉或架空编译期 SSID/PASS |
| `main/wifi_ cred.hpp` / 并入 `wifi_time` | NVS 读写 `ssid`/`pass`（命名空间 `wifi`） |
| `main/wifi_time.cpp` / `.hpp` | 从 NVS 启动 STA；提供 `wifi_clear_credentials`、`wifi_has_credentials` |
| `main/wifi_provision.cpp` / `.hpp` | SoftAP 启停、HTTP POST 收凭证、触发重启 |
| `main/provision_scene.cpp` / `.hpp` | 屏上状态；长按开始 / 短按取消或切走 |
| `main/main.cpp` | 场景 16 = provision；`% 17`；长按路由 |
| `main/CMakeLists.txt` | 加入新源文件；`REQUIRES esp_http_server` |

---

### Task 1: 写死照片服务器 + NVS 凭证 API

**Files:**
- Modify: `main/wifi_config.h`
- Modify: `main/wifi_time.hpp`
- Modify: `main/wifi_time.cpp`

- [ ] **Step 1: 更新 `wifi_config.h`**

```cpp
#pragma once

// 开发兜底：非空时优先于 NVS（正式产品保持空串，只用 NVS 配网结果）。
#define FISH_WIFI_SSID ""
#define FISH_WIFI_PASS ""

#define FISH_PHOTO_SERVER "https://blog.utilz.top"
```

- [ ] **Step 2: 扩展 `wifi_time.hpp`**

```cpp
#pragma once

void wifi_start();
bool wifi_connected();
bool time_valid();
bool wifi_has_credentials();
void wifi_clear_credentials();
bool wifi_save_credentials(const char* ssid, const char* pass);
```

- [ ] **Step 3: 在 `wifi_time.cpp` 实现 NVS 读写**

命名空间 `wifi`，键 `ssid`、`pass`（字符串）。  
`wifi_start()` 逻辑：

1. `FISH_WIFI_SSID[0]` 非空 → 用编译期值（开发）。
2. 否则从 NVS 读；都空则打日志返回（不启 Wi‑Fi）。
3. 否则现有 STA + SNTP 流程。

`wifi_clear_credentials()`：擦除 NVS 键并 `esp_wifi_disconnect`/`stop`（若已 init）。  
`wifi_save_credentials`：写入 NVS 并 commit。

- [ ] **Step 4: 编译**

```bash
source ~/esp/esp-idf-v5.5.2/export.sh && cd ~/Desktop/esp32/fished && idf.py build
```

Expected: 成功。

---

### Task 2: SoftAP + HTTP 配网模块

**Files:**
- Create: `main/wifi_provision.hpp`
- Create: `main/wifi_provision.cpp`
- Modify: `main/CMakeLists.txt`

- [ ] **Step 1: 头文件 API**

```cpp
#pragma once

enum class ProvState : uint8_t { Idle, Portal, Saving, Rebooting };

bool wifi_provision_start();   // 清凭证 + SoftAP + HTTP
void wifi_provision_stop();    // 关门户，回到可空闲
ProvState wifi_provision_state();
const char* wifi_provision_ap_ssid();  // 如 Fished-BC78
```

- [ ] **Step 2: 实现 SoftAP**

- AP SSID：`Fished-` + MAC 后 2 字节十六进制（大写）。
- 开放网络（无密码）。
- `esp_netif_create_default_wifi_ap()`；模式 `WIFI_MODE_AP`（若 STA 已起：先 stop，再切 AP）。
- HTTP：`esp_http_server` 端口 80。
  - `GET /`：简单 HTML 表单（SSID、密码）。
  - `POST /save`：解析 `application/x-www-form-urlencoded`，调用 `wifi_save_credentials`，响应「OK，重启中」，设状态 `Rebooting`，延迟 ~800ms 后 `esp_restart()`。

- [ ] **Step 3: CMake**

在 `SRCS` 加 `wifi_provision.cpp`；`REQUIRES` 加 `esp_http_server`。

- [ ] **Step 4: 编译**

```bash
idf.py build
```

Expected: 成功。

---

### Task 3: 配网场景 UI

**Files:**
- Create: `main/provision_scene.hpp`
- Create: `main/provision_scene.cpp`
- Modify: `main/CMakeLists.txt`

- [ ] **Step 1: API**

```cpp
#pragma once
void provision_frame(bool entered);
bool provision_handle_short(); // true = 已消费（取消热点），false = 应切场景
bool provision_handle_long();  // 开始配网
```

- [ ] **Step 2: 绘制（参考 `info_scene`）**

`display_copy_bg(true)` + `font_draw` / 居中：

| 状态 | 文案 |
|------|------|
| Idle | 标题「配网」；「长按开始」；「短按切换」 |
| Portal | 「连 Fished-xxxx」；「打开 192.168.4.1」；「短按取消」 |
| Saving/Rebooting | 「配网成功」；「重启中…」 |

`entered==true` 时强制重绘。

- [ ] **Step 3: 按键**

- `provision_handle_long`：`wifi_clear_credentials()` + `wifi_provision_start()`。
- `provision_handle_short`：若 `Portal` → `wifi_provision_stop()` 回 Idle，返回 true；若 Idle → 返回 false（交给 main 切场景）。

- [ ] **Step 4: 编译**

```bash
idf.py build
```

---

### Task 4: 接入 main 场景环

**Files:**
- Modify: `main/main.cpp`

- [ ] **Step 1: 场景数 16 → 17**

- `LoadScene`：`scene > 16 ? 0 : scene`
- 短按：`scene = (scene + 1) % 17`
- 名称表加 `case 16: name = "provision"`
- 短按：若 `scene == 16` 且 `provision_handle_short()` 为 true，则 **不要** 切场景，只重绘。
- 长按：`scene == 16` → `provision_handle_long()`；保留 tank 喂食、photo 传图。
- 帧循环：`scene == 16` → `provision_frame(entered)`。

- [ ] **Step 2: 编译烧录**

```bash
idf.py -p /dev/cu.usbmodem2101 build flash
```

- [ ] **Step 3: 手工验收**

1. 短按切到配网场景，见「长按开始」。
2. 长按 → 出现 `Fished-xxxx` 与 `192.168.4.1`。
3. 手机连热点，打开页面，提交家里 Wi‑Fi。
4. 屏显成功并重启；重启后 info 场景不再长期「未联网」（能连上时）。
5. 再进配网长按：可清凭证重配；热点中短按可取消。

---

## Spec coverage

| Spec 项 | Task |
|---------|------|
| SoftAP 网页只配 SSID/密码 | 2 |
| 配网场景 + 长按开始 | 3–4 |
| 清凭证重配 | 2–3 |
| 成功软重启 | 2 |
| 屏上状态 | 3 |
| 照片服务器写死 | 1 |
| NVS 存 Wi‑Fi | 1 |

## 非目标（本计划不做）

- Captive DNS、扫描 AP 列表、配网页改服务器地址、HTTPS 配网门户。
