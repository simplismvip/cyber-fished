# fished 转接板 PCB 设计

- 日期：2026-12-12
- 状态：已与用户确认结构 / 电气 / 生产三节
- 相关：现有固件 `main/board_config.h`；参考工程 `/Users/ming/Desktop/esp32/voices/hardware/carrier`

## 目标

做一块可放进小盒子的转接板，把现有模块集成掉杜邦线：

- ESP32-C3 SuperMini
- 1.54″ ST7789 TFT。排针 8×2.54，在模组短边。资料上模组 PCB 32.00 × 43.72 mm。长边沿 X 放在板内：用户层框 X 3.14~46.86、Y 9~41
- AHT20 温湿度（3V3 / GND / SCL / SDA）
- 可选 INMP441 麦克风（第一版可空贴，在背面）
- 前边侧向 BOOT（PTS645），给外壳前壁开孔

成功标准：焊排母后模块可插拔；USB 贴 Y=0 朝外；按现有固件引脚即可点亮；侧向 BOOT 从前边伸出。

## 机械结构

| 项 | 决定 |
| --- | --- |
| 板框 | 约 50×50 mm，四角 R2，四角安装孔（M2 或 M2.5，孔距画板时定） |
| 叠层 | **正面**：TFT + 前边侧向 BOOT；**背面**：ESP SuperMini、AHT20、MIC 预留 |
| TFT | 排针 J6 在 (43.86, 16.11)，8×2.54，沿 +Y，第 1 脚朝 USB。用户层框 43.72×32.00 是模组外形，整块在板内 |
| ESP | 背面；第 1 脚（USB 端）在 Y=2.36，USB 贴 Y=0 朝外；天线朝板内 |
| AHT20 | 背面 1×4×2.54 排母，原点 (35.2, 46.5)，在屏下方 |
| INMP441 | 背面预留两排 1×3，圆心 (11.5, 31.69)，可空贴 |
| BOOT | 侧向 `PTS645`，焊盘 (27.25, 48.2)，旋转 180°，杆伸出 Y=50。外壳孔开在前壁 |
| 安装方式 | 模块焊排针，插板载排母（与 voices 相同） |

参考尺寸（来自 voices 实测/资料，本板沿用孔距）：

| 模块 | 同一排脚距 | 两排中心距 |
| --- | --- | --- |
| ESP32-C3 Super Mini 2×8 | 2.54 mm | 15.24 mm |
| INMP441 圆形模组 2×3 | 2.54 mm | 7.62 mm |
| TFT / AHT20 / BOOT | 2.54 mm | 单排 |

## 电气

### 电源

- 仅由 SuperMini USB-C 供电，板上不另加 LDO
- TFT `VCC`、`BL`，AHT20 的电源脚，MIC `VDD` 均接 3V3。AHT20 模块上该脚常印 VIN，板子丝印写 3V3
- 共地；双层地敷铜 + 过孔缝合

### TFT（丝印顺序）

`GND · VCC · SCL · SDA · RST · DC · CS · BL`

| 屏脚 | ESP32-C3 | 备注 |
| --- | --- | --- |
| GND | GND | |
| VCC | 3V3 | |
| SCL | GPIO4 | SPI SCK |
| SDA | GPIO6 | SPI MOSI |
| RST | GPIO3 | |
| DC | GPIO10 | |
| CS | GPIO7 | |
| BL | 3V3 | 常亮，不占 GPIO |

与当前 `board_config.h` 一致。

### AHT20

| 模块 | ESP |
| --- | --- |
| 3V3（模块上或印 VIN） | 3V3 |
| GND | GND |
| SCL | GPIO21 |
| SDA | GPIO20 |

### 外置 BOOT

- 前边侧向开关：GPIO9 — 开关 — GND（与 SuperMini 板载 BOOT 并联）
- 可选 10k 上拉到 3V3（默认可不贴，依赖内部上拉）

### INMP441 预留（默认可不焊）

| MIC | ESP |
| --- | --- |
| SCK | GPIO0 |
| WS | GPIO1 |
| SD | GPIO5 |
| L/R | GND（左声道） |
| VDD | 3V3 |
| GND | GND |

避开 GPIO2（strapping）、GPIO8（板载 LED）、GPIO9（BOOT）、屏与 I2C 占用脚，以及未引出的 USB 脚。

### LED

继续使用 SuperMini 板载 GPIO8 蓝灯；转接板不另加状态灯。

## 实现与生产

- 工程路径：`hardware/carrier/`（对齐 voices 目录习惯）
- 用脚本生成板框与排母孔位（参考 `voices/hardware/carrier/gen_board.py`），避免手拖孔距误差
- 双层板。USB 贴 Y=0。天线在模块内侧（第 8 脚之外），那一块少铺铜、少放高件
- SPI 尽量短；I2S 为 MIC 预留走线
- 丝印印在排针外侧。J6 顺序 GND VCC SCL SDA RST DC CS BL；J5 顺序 3V3 GND SCL SDA
- Dwgs.User 画 TFT 模组外形 43.72×32.00（X 3.14~46.86，Y 9~41）、ESP 18×22.5（USB 贴 Y=0）、MIC ⌀14.4

### 交付物

1. 原理图 + PCB
2. 100% 比例预览 PDF（对孔）
3. 嘉立创 Gerber zip
4. 外壳尺寸表：板框、TFT 开窗、BOOT 孔、MIC 孔、USB 槽
5. 固件：`board_config.h` 增加 MIC 预留脚宏（麦克风功能可后做）

### 本版明确不做

- 完整 3D 外壳建模（只出尺寸表）
- 电池 / 充电 / 5V 输入
- 第一版强制焊接或启用麦克风固件

## 风险与注意

- 双面插件总厚增加，外壳内高需按排母+模块估算（voices 正面总高约 11 mm；本板双面需分别计）
- GPIO0 兼作 strapping：麦克风未用时悬空/仅排母空贴需确认上电不受影响；若空贴排母，SCK 网络仅到焊盘，保持未驱动即可
- 紧凑 50×50 下背面 ESP 与正面屏排母过孔可能打架，脚本布局时需做通孔避让检查
