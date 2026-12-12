# 赛博鱼缸固件 Review 问题清单

- 生成时间：2026-12-12
- 对应提交：`944831c`（feat: GPIO8 状态灯，并加固传图 TLS 与配网流程）
- 范围：固件（`main/`）、配网与传图链路、照片服务端（`tools/photo-web/`）、构建配置
- 状态：**待修复**（修完一项就把该项的 `- [ ]` 改成 `- [x]`，并更新上面的进度表）

---

## 进度

| 优先级 | 总数 | 已完成 |
|---|---|---|
| P0 阻断 | 8 | 7 |
| P1 重要 | 13 | 5 |
| P2 改善 | 9 | 0 |
| P1 补充 | 1 | 0 |
| 回归 | 3 | 3 |
| 根因 | 1 | 1 |
| **合计** | **35** | **14** |

另有 5 项「需要真机测量」的前置基线，不计入修复进度。

---

## 基线数据（修复前后对照用）

| 项 | 数值 | 来源 |
|---|---|---|
| app 分区大小 | 1,536,000 B | `build/partition_table/partition-table.bin` |
| 当前固件大小 | 1,414,496 B | `build/fished.bin` |
| Flash 剩余 | 121,504 B（已用 92.1%） | 计算 |
| 4 MB 中未使用 | 2,596,864 B（2.48 MB） | `SINGLE_APP_LARGE` 把 app 锁在 1.5 MB |
| SRAM 可用总量 | 321,808 B | 链接脚本 `dram0_0_seg` |
| 静态占用 | 239,448 B（74.4%） | `.iram0.text` 90,624 + `.dram0.data` 12,416 + `.dram0.bss` 136,408 |
| 其中帧缓冲 | 115,200 B | `display.cpp` 的 `s_fb_storage` |
| **堆可用** | **约 82,360 B（80 KB）** | 321,808 − 239,448 |
| 传图峰值占用 | 57,676 B | `s_live` 28,800 + `scratch` 28,876 |

---

## P0 阻断

### #01 配网场景文字全部缺字

- [x] 已修复（第二轮补上运行时截断）

**现象**：进入配网后屏幕几乎全空，看不到热点名和 `192.168.4.1`。

**位置**：`tools/gen_assets.py` 的 `render_font()`、`main/provision_scene.cpp`

**原因**：字库按字号分组，每组收录的字符是固定的。`font_draw` 找不到字形时静默跳过，不报错也不画占位符。

已直接解析 `main/generated/font.bin`（`FNT1`，72 个字形）核对，与 `gen_assets.py` 的源字符串一致；下表是按实际二进制逐字比对的结果。

| 分组 | 字号 | 收录字符 |
|---|---|---|
| 0 | 22px | 时间温度湿度未联网短按切换场景对时中等待传图取消接收已超配置服务器连不上完成 BOOT |
| 1 | 32px | `0123456789:.-°C%` |
| 2 | 64px | `0123456789:` |
| 3 | 40px | 新年快乐生日 |

实际显示情况：

| 状态 | 代码里的字符串 | 字号 | 屏幕实际显示 |
|---|---|---|---|
| Portal | `连 Fished-XXXX` | 0 | 只有「连」 |
| Portal | `打开 192.168.4.1` | 0 | **全空**（数字只在分组 1/2） |
| Portal | `短按取消` | 0 | 正常 |
| 空闲 | `配网` | 2 | **全空**（分组 2 只有数字和冒号） |
| 空闲 | `长按开始` | 0 | 只有「按」 |
| 成功 | `配网成功` | 1 | **全空** |
| 成功 | `重启中…` | 0 | 只有「中」 |

**修法**：
1. 分组 0 补上：`配网成功重启长开打始功` 和 `…`（U+2026）
2. `配网`、`配网成功` 想用大字号的话，给分组 1/2 也补对应汉字；或者直接改用分组 0
3. `打开 192.168.4.1` 里的数字需要单独处理（分组 0 没有数字）

**验证**：重新生成 `font.bin` 后进配网场景，三种状态都要能看到完整文字。

---

### #02 取消配网后 WiFi 永久关闭且凭证已删

- [x] 已修复

**现象**：配网场景长按 → 短按取消 → 设备从此断网，传图场景永远显示「未联网」，只能重启。重启后因为没凭证又回到配网场景，形成死循环。

**位置**：`main/wifi_provision.cpp` 的 `wifi_provision_start()` / `wifi_provision_stop()`、`main/provision_scene.cpp` 的 `provision_handle_short()`

**原因**：
1. `wifi_provision_start()` 第一件事就是 `wifi_clear_credentials()`，擦掉 NVS 并 `esp_wifi_stop()`
2. `wifi_provision_stop()` 只调 `esp_wifi_stop()`，STA netif 和事件处理器还注册着，但没有任何路径重新 `esp_wifi_start()`
3. 凭证已擦除，`main.cpp` 开机判定 `!wifi_has_credentials()` 又会强制回到配网场景

**修法**：
- `provision_handle_short()` 取消热点时，恢复 STA 连接（凭证要等到配网成功才提交，见 #03）
- 或者取消时把旧凭证写回 NVS 再重启

**验证**：已有凭证的设备 → 进配网场景长按 → 短按取消 → 短按切到传图场景 → 长按应该能正常建会话。

---

### #03 配网先删凭证再操作，失败无法回退

- [x] 已修复（第二轮补上失败路径回滚）

**现象**：配网过程中任何一步失败，凭证已经没了，设备既连不上原网络也没有热点。

**位置**：`main/wifi_provision.cpp` 的 `wifi_provision_start()`

**原因**：

```cpp
bool wifi_provision_start() {
    wifi_clear_credentials();   // 第一件事就擦 NVS + 停 STA
    ...
    esp_wifi_set_mode(...)      // 后面任何一步失败都回不去
```

`set_mode` / `set_config` / `wifi_start` / `httpd_start` 任一失败都回不到原状态。

**修法**：改成「全部成功后再提交凭证」。启动 SoftAP 前不要动 NVS，等 `SavePost` 收到新凭证并验证能连上之后再写。

**验证**：故意让 `esp_wifi_set_mode` 失败（或在 `httpd_start` 前 return），确认原凭证还在、设备重启后还能连上原网络。

---

### #04 传图场景「短按取消」会切走场景

- [x] 已修复（第二轮补上取消后写回 Wait 的竞态）

**现象**：等待传图时短按，屏幕提示「短按取消」，实际取消后直接跳到了下一个场景（配网）。

**位置**：`main/main.cpp` 短按分支

**原因**：

```cpp
if (ev == ButtonEvent::Short) {
    if (scene == 15 && photo_waiting()) {
        photo_cancel();          // 没有 else，继续往下走
    }
    ...
    scene = (scene + 1) % kSceneCount;   // 被踢到配网场景
```

配网场景用 `provision_handle_short()` 返回 `true` 来吞掉按键，传图场景缺了这个守卫。

**修法**：仿照配网场景，加一个 `photo_handle_short()` 返回 `true` 吞掉按键。

**验证**：等待传图时短按，应该回到照片显示，场景不变；再短按才切场景。

---

### #05 传图每次轮询都做完整 TLS 握手

- [x] 已修复（仅做了降频，连接复用未做）

**现象**：等待传图的 120 秒里，屏幕周期性定住。

**位置**：`main/photo_scene.cpp` 的 `HttpExchange()`

**原因**：
- 每次调用都 `esp_http_client_init` → `perform` → `cleanup`，没有连接复用
- ESP-IDF 的 mbedtls 会话缓存在 client 实例之间不保留，所以每次都是全新握手
- C3 上一次握手（ECDHE + 证书链校验）几百毫秒 CPU
- 传图任务优先级 4，主循环跑在 app_main 默认任务上。`esp_task.h` 里 `ESP_TASK_MAIN_PRIO = ESP_TASK_PRIO_MIN + 1 = 1`，握手期间渲染被抢占
- 120 秒会话约 80 次握手
- 每 1.5 秒创建销毁一次 TLS 上下文，等于每 1.5 秒在堆上做一轮大块分配释放，加剧碎片化

**修法**（按代价从低到高）：
1. 轮询间隔从 1500 ms 拉到 5000–10000 ms，握手次数降一个量级
2. 轮询用 HTTP 明文，只在取图时用 HTTPS（需要在服务端加一个明文状态端点）
3. `cfg.keep_alive_enable = true` 并复用同一个 client 句柄

**验证**：等待传图期间观察屏幕是否还有卡顿；用 `esp_timer` 记录每次 `HttpExchange` 的耗时。

---

### #06 传图 CRC 完全没校验

- [x] 已修复

**现象**：截断或损坏的图片会静默显示成花屏，没有任何提示。

**位置**：`main/photo_scene.cpp` 的 `ParsePh24()`、`tools/photo-web/convert.py` 的 `pack_bin()`

**原因**：服务端在 12 字节头里写了 CRC32（偏移 8–11），固件只校验 magic 和宽高，CRC 一个字节都没读。

```python
# convert.py
header = MAGIC + struct.pack("<HHI", width, height, crc)   # 12 字节
```

```cpp
// photo_scene.cpp — 只检查了 magic 和 w/h
if (len < kBlob || std::memcmp(blob, "PH24", 4) != 0) return false;
const uint16_t w = blob[4] | (blob[5] << 8);
const uint16_t h = blob[6] | (blob[7] << 8);
if (w != PHOTO_W || h != PHOTO_H) return false;
```

**修法**：在 `ParsePh24` 里用 `esp_rom_crc32_le`（或 mbedtls 的 crc32）校验偏移 8–11 对 `blob + 12` 的 `kPayload` 字节，不匹配就拒绝并继续轮询。

**验证**：手动把 PH24 文件中间改一个字节再发，设备应该拒绝而不是显示花屏。

---

### #07 取消后图片仍会落地

- [x] 已修复（第二轮补上建会话窗口）

**现象**：用户取消传图后，照片还是被换成了新图。

**位置**：`main/photo_scene.cpp` 的 `photo_cancel()` / `ParsePh24()`

**原因**：`photo_cancel()` 只置 `s_cancel` 并切回 Show 模式。传输任务只在循环条件里查 `s_cancel`；如果取消发生在图片下载那 8 秒窗口内，`ParsePh24` 照样把新图 memcpy 进 `s_live`、置 `s_has_live = true`。

**修法**：`ParsePh24` 开头先查 `s_cancel.load()`，为真则直接返回 false 不写 `s_live`。

**验证**：等待传图时点发送，立刻短按取消；图片不应该被替换。

---

### #08 堆只剩 80 KB，传图峰值要 57.7 KB

- [ ] 已修复

**现象**：传图时 `malloc` 失败或 TLS 分配失败，表现为「连不上」这种看不出原因的消息。

**位置**：`main/photo_scene.cpp` 的 `EnsureLiveBuffer()` / `TransferTask()`、`main/display.cpp` 的 `s_fb_storage`

**原因**：
- 帧缓冲改成静态数组后（115,200 B），堆只剩约 82,360 B
- `s_live` 28,800 B 常驻不释放
- 传输任务再 `malloc(kBlob + 64)` = 28,876 B
- 合计 57,676 B，占堆 72%，留给 TLS 握手 + http client + WiFi 缓冲只有约 22 KB
- mbedtls 在 `SSL_IN_CONTENT_LEN=4096` 下握手大约需要 16–20 KB

**修法**（任选或组合）：
1. 把 `s_live` 改成静态数组 —— **无效**。SRAM 总量固定，从堆挪到 .bss 只是把 28,800 B 从堆移到静态区，堆从 82 KB 掉到 53 KB，TLS 握手反而更紧
2. **去掉 `scratch`，图片直接流式写进 `s_live`** —— 唯一能省下 28,876 B 的办法，峰值从 57,676 B 降到 28,800 B
3. `CONFIG_LWIP_MAX_SOCKETS` 从 10 降到 4（见 #27）
4. `CONFIG_MBEDTLS_SSL_IN_CONTENT_LEN` 从 4096 降到 2048（需实测握手是否还能过）

**方案 2 有取舍，需要先定**：图片直接写进 `s_live` 意味着传输过程中显示缓冲被覆盖。如果用户在图片下载那 8 秒窗口内按了取消，之前上传的那张照片会被写坏。要么接受这个行为（取消即回退到内置默认图），要么保留双缓冲（省不下内存）。

**当前状态：未修。** 建议先按文末「需要真机测量」拿到传图时的实际堆水位，再决定值不值得为省 28 KB 接受照片丢失的风险。

**验证**：在 `TransferTask` 入口、每次 `malloc` 之后、每次 `HttpExchange` 前后打印：
```cpp
ESP_LOGW(kTag, "free=%u largest=%u",
         (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
         (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
```
确认传图全流程中 `largest` 始终 > 0。

---

## P1 重要

### #09 配网热点是开放的，表单明文

- [ ] 已修复

**位置**：`main/wifi_provision.cpp` 的 `wifi_provision_start()`、`RootGet()`、`SavePost()`

**现象**：`WIFI_AUTH_OPEN` + `password[0] = '\0'`，配网页是 HTTP 明文表单。范围内任何人可以连上并 POST 一组自己的 SSID/密码，设备重启后就连到攻击者指定的 AP。

**修法**：给 SoftAP 加固定密码（从 MAC 派生，显示在屏幕上），或者至少给 `/save` 加一个一次性 token。

**验证**：手机连热点时应该要求输入密码。

---

### #10 重复长按会建双 netif 并留下错乱状态

- [x] 已修复（第二轮补上失败回滚 STA）

**位置**：`main/provision_scene.cpp` 的 `provision_handle_long()`、`main/wifi_provision.cpp` 的 `wifi_provision_start()` / `StartHttpServer()`

**现象**：配网场景里连按两次长按，屏幕继续显示「连 Fished-xx」，但热点其实已经关了。

**原因**：
- `provision_handle_long()` 不检查当前状态，直接调 `wifi_provision_start()`
- `esp_netif_create_default_wifi_ap()` 返回值没检查，第二个 netif 泄漏
- `StartHttpServer()` 没检查 `s_server != nullptr`，会去 `httpd_start` 第二个实例，失败
- 失败后走 `esp_wifi_stop(); return false;`，但 `s_state` 还是 `Portal`

**修法**：`provision_handle_long()` 先判断 `wifi_provision_state() == ProvState::Idle`；`StartHttpServer()` 开头加 `if (s_server) return true;`；`s_state` 在失败路径上回滚。

**验证**：Portal 状态下连按三次长按，热点应该一直在，屏幕显示不变。

---

### #11 配网表单 body 上限 255 字节

- [ ] 已修复

**位置**：`main/wifi_provision.cpp` 的 `SavePost()` / `ParseFormField()`

**现象**：长 SSID + 长密码时，可能静默存进一个截断的密码，用户怎么都连不上且看不出原因。

**原因**：
- `body[256]`，超出 255 字节的部分不从 socket 读走
- `ParseFormField` 的 `tmp[128]`，单字段编码后超过 127 字节直接返回 false
- SSID 最长 32 字节、密码最长 63 字节，URL 编码后最坏 96 + 189 + 字段名 ≈ 295 字节
- 中文明文 SSID 编码膨胀 3 倍，很容易碰到 128 的单字段上限

**修法**：`body` 提到 512，`tmp` 提到 256；并在读满时明确返回 400 而不是静默截断。

**验证**：用 32 字节中文 SSID + 63 字节含特殊字符的密码提交，应该能完整保存。

---

### #12 配网成功后仍然停在配网场景

- [ ] 已修复

**位置**：`main/wifi_provision.cpp` 的 `SavePost()`、`main/main.cpp` 的开机逻辑

**现象**：配网成功重启后，用户看到的是「配网 / 长按开始」，得自己短按才回到鱼缸。

**原因**：`SavePost` 成功 → 存凭证 → 800 ms 后 `esp_restart()`。重启后 `wifi_has_credentials()` 为真，不强制切场景，`LoadScene()` 读回上次保存的 16。

**修法**：`SavePost` 成功时把 NVS 里的 scene 写成 0（鱼缸），或者在 `main.cpp` 里记录一个「刚配完网」的标志。

**验证**：配网成功后设备重启，应该直接进鱼缸。

---

### #13 Rebooting 窗口内短按会切走场景

- [x] 已修复

**位置**：`main/provision_scene.cpp` 的 `provision_handle_short()`

**原因**：只判断了 `Portal` 和 `Saving`，漏了 `Rebooting`（800 ms 窗口）。

**修法**：加上 `|| state == ProvState::Rebooting`。

---

### #14 图片下载中断即整个会话作废

- [x] 已修复

**位置**：`tools/photo-web/app.py` 的 `device_image()`、`tools/photo-web/device_session.py` 的 `take_image()`

**现象**：TCP 在传 28.8 KB 途中断了，blob 没了、会话也没了，用户必须重新长按。

**原因**：`take_image()` 是破坏性读取——立刻把 `session.image` 清空、状态置 `done`，然后 `device_image()` 才 `close_session`。设备端重试 GET 只会拿到 404，然后空转到超时。

**修法**：`take_image()` 改成非破坏性读取，设备确认收到（调 `/close` 或一个 `/ack`）后再清空；或者失败时把 blob 放回去允许重试。

**验证**：传图时断开设备 WiFi 再恢复，设备应该能重新拿到同一张图。

---

### #15 服务端图片接口无鉴权无限流

- [ ] 已修复

**位置**：`tools/photo-web/app.py` 的 `device_image()`、`device_send()`

**现象**：`GET /api/device/session/{code}/image` 只凭 6 位短码就能取图，没有设备身份校验，也没有限流。短码空间 100 万，公网可枚举。照片可能是私人内容。

**修法**：
- `/session` 创建时返回一个设备 token，`/image` 要求带上
- 对 `/api/device/*` 加限流

**验证**：不带 token 请求 `/image` 应该返回 403。

---

### #16 在线判定窗口过窄

- [x] 已修复

**位置**：`tools/photo-web/device_session.py` 的 `upload_image()`、`main/photo_scene.cpp` 的 `HttpExchange()`

**现象**：一次网络抖动就让网页端判定「设备似乎已离开」，用户白填一次。

**原因**：服务端要求 `now - last_seen <= 8`，而固件 HTTP 超时正好是 8000 ms。一次超时的轮询就可能把窗口撑爆。

**修法**：服务端窗口放宽到 20 秒，或者固件超时降到 5000 ms。

---

### #17 s_code / s_mode 竞态

- [ ] 已修复

**位置**：`main/photo_scene.cpp`

**现象**：短码显示可能出现半截字符；模式切换可能在传输任务和主循环之间撕裂。

**原因**：`s_task_busy` / `s_cancel` 用了 `std::atomic`，但 `s_code[8]` 和 `s_mode` 是普通变量，传输任务写、主循环读。

**修法**：用双缓冲 + 原子指针交换，或者加一个轻量 mutex。

---

### #18 等待画面每帧全屏刷新

- [ ] 已修复

**位置**：`main/photo_scene.cpp` 的 `photo_frame()`

**现象**：等待传图期间每帧 `display_flush_full()`（约 23 ms），但内容只在短码出现时变一次。

**修法**：只在 `s_code` 变化时重绘；或者用 `display_dirty_add` 只刷文字所在的行。

---

### #19 前端尺寸选择器 4 个选项里 3 个是废的

- [ ] 已修复

**位置**：`tools/photo-web/static/index.html` 的 `#size`、`main/photo_scene.cpp` 的 `ParsePh24()`

**现象**：选 60/160/240 生成的图片设备端一律拒绝，日志打 `bad image`，然后空转到 120 秒超时，屏幕显示「已超时」。用户看不出是尺寸选错了。

**原因**：下拉框给了 60 / 120 / 160 / 240 四个选项，服务端照着缩放，但设备端 `PHOTO_W` 是编译期常量 120，`ParsePh24` 只认 120×120。

```cpp
constexpr int kSrc = PHOTO_W;                      // 来自 photo240.h，写死 120
if (w != PHOTO_W || h != PHOTO_H) return false;
```

**修法**：前端把下拉框锁死成 120（改动小得多）；或者固件按 `PHOTO_W` 动态支持多档并重算 `kScale`。

**注意**：如果走固件多档方案，`DrawCrt` 里 `line[x >> 1]` 的采样方式要跟着改，否则 60 档会越界读。

---

### #20 4 MB Flash 有 2.48 MB 完全闲置

- [ ] 已修复

**位置**：`sdkconfig.defaults`

**现象**：app 分区已用 92.1%（剩 121,504 B），而 4 MB 里有 2,596,864 B 躺着没用。

**原因**：`CONFIG_PARTITION_TABLE_SINGLE_APP_LARGE` 把 app 锁死在 1.5 MB。

**修法**：换自定义分区表，把 app 扩到 2 MB 以上，或者加一个 OTA 槽位（当前完全没有 OTA 能力）。

---

### #21 bg_dim 白占 115 KB Flash

- [ ] 已修复

**位置**：`main/CMakeLists.txt`、`main/generated/bg_dim.rgb565`、`main/provision_scene.cpp`

**现象**：一整张 115 KB 的背景只给配网场景当底图用，正好是 Flash 剩余空间的全部。

**修法**：删掉 `bg_dim.rgb565`，配网场景用 `display_copy_bg(false)` 后叠一层半透明暗色蒙版；或者运行时逐行生成。

---

## P2 改善

### #22 玫瑰场景画质大幅下调（需确认是否有意）

- [ ] 已确认 / 已修复

**位置**：`main/rose_scene.cpp`

**改动**：
- `kSteps` 520 → 120（曲线分段少 4.3 倍，半径 98 时每段约 5 px）
- `kLayers` 4 层 → 2 层（去掉了蓝色 0.56 和米白 0.34 两层）
- `Plot2`（2×2 像素）→ `Plot`（单像素），线条从 2px 变 1px

`preview/rose.gif` 从 710 KB 掉到 195 KB，跟这个改动对得上。

**性能影响**：原来 4 × 520 = 4160 次浮点 `sin`/`cos`（C3 没有 FPU），现在 2 × 120 = 240 次，省了 17 倍。

**代价**：玫瑰从四层花瓣变成两圈 1px 折线，多边形感明显。

**建议**：在 `kSteps` 上找平衡点（比如 240 步 + 保留 2px 线宽），或者把 `sin`/`cos` 换成查表——`blit.cpp` 里已经有现成的 256 点正弦表。

**参考**：花瓣场景这次的定点重写（`petal_scene.cpp`）质量很高，思路可以照搬。

---

### #23 16/17 场景每帧全屏刷新

- [ ] 已修复

**位置**：`main/display.cpp`、各 `*_scene.cpp`

**现象**：`display.cpp` 实现了脏矩形刷新（`display_dirty_add` / `display_flush_dirty`），但只有鱼缸场景在用。

实测：15 个 `*_scene.cpp` 文件**全部**调用 `display_flush_full()`，**没有一个**调用 `display_flush_dirty()`。其中 `count_scene.cpp` 一个文件覆盖跨年和生日两个场景，所以是 17 个场景里 16 个全屏刷新、只有鱼缸走脏矩形。

**影响**：40 MHz SPI 下推 115,200 字节约 23 ms，加上 memcpy 进 DMA 条带的开销，约占 50 ms 帧预算的 46%。

**修法**：给其余场景接上脏矩形刷新。鱼缸场景（`tank.cpp`）的实现可以直接参考。

---

### #24 DrawCrt 每帧 57,600 像素 × 3 次乘除

- [ ] 已修复

**位置**：`main/photo_scene.cpp` 的 `DrawCrt()` / `Dim565()`

**现象**：每帧对 57,600 个像素做 `Dim565`（每个像素 3 次乘除），粗估 10–15 ms。**这是估算，没有实测。**

**修法**：`Dim565` 里的 `/ 255` 改成 `(x + 1 + (x >> 8)) >> 8` 或预计算查找表；`s_row` 的取值范围只有 256 种，可以按行预生成整行缩放表。

**验证**：用 `main.cpp` 里的 `SCENE_BENCH` 开关（改成 1）自动轮切场景并打帧率。

---

### #25 传图任务栈 8192 偏紧

- [ ] 已修复

**位置**：`main/photo_scene.cpp` 的 `TransferTask()`

**修法**：实测 `uxTaskGetStackHighWaterMark`，不够就提到 10240 或 12288。

**验证**：在 `TransferTask` 退出前打印高水位。

---

### #26 FlushSpan 的 DMA 分配失败没有错误路径

- [ ] 已修复

**位置**：`main/display.cpp` 的 `FlushSpan()`、`main/main.cpp`

**现象**：`heap_caps_aligned_alloc` 失败时只打日志就 return，`main.cpp` 没有错误路径，屏幕静默定住。

**修法**：`display_init()` 里预先分配好 strip 并返回 false，或者暴露一个 `display_flush_failed()` 让主循环能感知。

---

### #27 LWIP_MAX_SOCKETS 偏大

- [ ] 已修复

**位置**：`sdkconfig.defaults`

**现象**：`CONFIG_LWIP_MAX_SOCKETS=10`，C3 上每个 socket 都占 RAM，这个场景用不到 4 个。

**修法**：降到 4。配合 #08 一起做，收益直接体现在堆水位上。

---

### #28 /api/convert 无上传大小上限

- [ ] 已修复

**位置**：`tools/photo-web/app.py` 的 `api_convert()`

**现象**：`await file.read()` 整体读入上传文件，没有大小限制。公网部署时大文件会打爆服务端内存。

**修法**：先查 `Content-Length` 或在流式读取时累计，超过 10 MB 就返回 413。

---

### #29 40 MHz SPI 可以试 80 MHz

- [ ] 已验证

**位置**：`main/board_config.h` 的 `BOARD_LCD_PCLK_HZ`

**说明**：当前接线走的是 GPIO4/6/7，正是 C3 的 FSPI 原生 IOMUX 脚，可以跑到 80 MHz。走 GPIO 矩阵路由的引脚会有额外延迟，40 MHz 以上容易出错——现在的接法避开了这个问题。

**修法**：先在 40 MHz 下确认稳定，再用短杜邦线试 80 MHz。出花屏就退回去。

**收益**：全屏刷新时间直接减半，对 #23 是很大的缓解。

---

### #30 app.js 每帧新建 canvas

- [ ] 已修复

**位置**：`tools/photo-web/static/app.js` 的 `drawCrtFrame()`

**现象**：每帧 `document.createElement("canvas")` + `getImageData`，60fps 下 GC 压力偏大。桌面浏览器上能接受，不是问题。

**修法**：把 `src` canvas 和 `srcData` 提到函数外，只在 `previewImg` 变化时重建。

---

## 需要真机测量才能定论

这几项没有串口日志支撑，修复前建议先测一遍基线：

- [ ] **堆水位**：传图全流程中 `heap_caps_get_free_size` / `get_largest_free_block` 的最小值（对应 #08）
- [ ] **各场景帧率**：把 `main.cpp` 的 `SCENE_BENCH` 改成 1，烧录后看串口输出的 `bench <scene>: x.x fps, avg Nms, max Nms, free N`
- [ ] **传图任务栈高水位**：`uxTaskGetStackHighWaterMark`（对应 #25）
- [ ] **每次 TLS 握手耗时**：在 `HttpExchange` 前后打 `esp_timer_get_time()`（对应 #05）
- [ ] **SPI 80 MHz 稳定性**（对应 #29）

---

## 回归与新增（2026-12-12 第三轮）

### #33 cancel 早退路径泄漏 scratch

- [x] 已修复

**现象**：每次「建会话过程中按取消」都会泄漏约 28.8 KB 堆。堆本来只剩 81 KB，两三次就耗尽，之后的传图和 TLS 握手会直接挂掉。

**位置**：`main/photo_scene.cpp` 的 `TransferTask()`

**原因**：上一轮加的 `s_cancel` 早退分支里漏了 `std::free(scratch)`——其他三个退出路径都有，只有这个新加的没有。

**修法**：
1. 补 `std::free(scratch)`
2. 调整顺序：先 `free` 再 `CloseSession()`。`CloseSession` 不碰 scratch，但它是完整的 HTTPS 握手，手上少压 28.8 KB 更稳
3. 审计了 `TransferTask` 的全部 5 个退出路径，确认都释放

**验证**：逐行核对 `free(` / `vTaskDelete` 配对。

---

### #34 esp_netif_create_default_wifi_ap 失败仍置位

- [x] 已修复

**位置**：`main/wifi_provision.cpp` 的 `wifi_provision_start()`

**现象**：AP netif 创建失败时，代码照样把 `s_ap_netif` 置 true。之后再进配网就会跳过建 netif，SoftAP 直到重启都拉不起来。

**修法**：判空后回滚 STA 并返回 false。注意这个函数失败时返回 `NULL` 而不是错误码——最初按 `esp_err_t` 写会编译失败，已改为判指针。

---

### #35 根因：字库运行时截断（原有 bug，2026-12-12 第二轮发现）

### #32 kMaxGlyphs=64 静默丢弃字形

- [x] 已修复

**现象**：字库二进制里有 108 个字形，运行时只载入前 64 个。字形按分组顺序排列，前 64 个几乎全是分组 0 的 22px 小字，**分组 1/2/3 整组被丢弃**——大时钟、温度湿度、倒计时文字全部空白。

**位置**：`main/assets.cpp:29`（`kMaxGlyphs = 64`）、`main/assets.cpp:111`（循环条件 `s_glyph_count < kMaxGlyphs`）

**这是原有 bug，不是本轮引入的**：

| 版本 | bin 字形数 | 实际载入 | 丢失 |
|---|---|---|---|
| 原版 `944831c` | 72 | 64 | 分组 2 的 `9:`、**分组 3 全部**（新年快乐生日） |
| 第一轮修复后 | 108 | 64 | **分组 1/2/3 全部** + 分组 0 的 `-ACDE` |

也就是说倒计时场景的「新年快乐」「生日快乐」**从来没显示过**，大时钟的 `9` 和 `:` 一直缺。第一轮扩字库时我把分组 0 撑到 69 个，把原本还能载入的分组 1/2/3 全挤了出去——**那一轮我验证了字库二进制的码点覆盖，却没检查运行时的载入上限，错误地报告「#01 已修复」**。

**修法**：
1. `kMaxGlyphs` 64 → 160（覆盖当前 108 个，留加字余量）
2. 载入时若 `glyphs > kMaxGlyphs` 打 `ESP_LOGE`——静默截断会让缺字表现为「屏幕一片空白」，极难定位

**代价**：`.bss` 137,408 → 137,560 B（+1,152 B = 96 个 Glyph × 12 B），堆相应从 82 KB 降到约 81 KB。

**验证**：脚本模拟运行时载入逻辑，25 条字符串（含 `新年快乐`/`生日快乐`/`19:59`/`25.5°C`）零缺字。

---

## P1 补充（本轮修复时发现）

### #31 配网写入错误凭证后无法自动回到配网

- [x] 已修复

**现象**：用户在配网页填了错的 SSID 或密码，凭证照样写进 NVS，设备重启后一直连不上，热点也不会自动开，只能自己短按切到配网场景再长按。

**位置**：`main/main.cpp` 开机逻辑、`main/wifi_provision.cpp` 的 `SavePost()`

**原因**：`main.cpp` 只在 `!wifi_has_credentials()` 时才自动开 SoftAP。凭证存在（哪怕是错的）就永远不进这条分支，而 `wifi_start()` 连不上时只是反复重连，不会有任何用户可见的反馈。

这是原有行为，不是本轮修复引入的——但 #03 改成「不再提前擦凭证」之后，用户更容易带着一份坏凭证卡住。

**修法**：STA 在 N 秒内拿不到 IP 就自动拉起 SoftAP；或者 `SavePost` 里先试连一次，连不上就返回错误页让用户重填，不写 NVS。

**验证**：填一个错的密码，设备应该能自己回到配网热点，而不是静默卡住。

---

## 附：已确认无问题的部分

这些我核对过，不需要动：

- `petal_scene.cpp` 的定点重写：旋转矩阵互逆正确、16.16 定点不溢出（最大中间值约 140,685）、高光条件与旧版等价
- `font.bin` +1620 B：传图场景的字符串全部有字形
- `main/CMakeLists.txt` 的 `status_led.cpp` 和 `mbedtls` 依赖：正确
- `board_config.h` 的 GPIO8 状态灯：注释说明了是启动配置脚，`status_led_init()` 在 `display_init()` 之后调用，时序没问题
- `aht20.cpp`：非阻塞状态机，每秒测一次，没有阻塞主循环
- `display.cpp` 把帧缓冲改成静态数组：方向正确，代价是堆只剩 80 KB（见 #08）
- 屏幕引脚避开了 C3 的 strapping 引脚（GPIO2/8/9），DC/RST 都没落在上面
