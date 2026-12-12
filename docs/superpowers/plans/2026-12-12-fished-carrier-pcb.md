# fished Carrier PCB Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 生成一块约 50×50 mm 的双面转接板，正面居中插 1.54″ TFT + 外置 BOOT + MIC 预留，背面插 ESP32-C3 SuperMini + AHT20，并导出嘉立创 Gerber 与外壳尺寸表。

**Architecture:** 仿 `voices/hardware/carrier`：用 Python 脚本从 KiCad 官方封装库生成 `carrier.kicad_pcb`（禁止手拖孔距）；原理图只做网络 parity；固件仅增加 MIC 预留宏。板坐标原点在左上角外侧，X 向右、Y 向下；ESP 在 **B.Cu** 侧，其余主要零件在 **F.Cu**。

**Tech Stack:** KiCad 9/10（本机 `/Applications/KiCad/KiCad.app`）、Python 3、`kicad-cli`、参考 `/Users/ming/Desktop/esp32/voices/hardware/carrier/gen_board.py`

**Spec:** `docs/superpowers/specs/2026-12-12-fished-carrier-pcb-design.md`

---

## File map

| 路径 | 职责 |
| --- | --- |
| `hardware/carrier/gen_board.py` | 唯一板图源：板框、封装、网络、走线、敷铜、丝印、绘图层 |
| `hardware/carrier/carrier.kicad_pcb` | 脚本输出，勿手改 |
| `hardware/carrier/carrier.kicad_sch` | 网络与封装引用，供 schematic-parity DRC |
| `hardware/carrier/carrier.kicad_pro` | KiCad 工程 |
| `hardware/carrier/check_layout.py` | 无 GUI 校验：板尺寸、TFT 居中、孔距、关键网络连通 |
| `hardware/enclosure/尺寸表.md` | 给 3D 外壳的毫米尺寸 |
| `main/board_config.h` | 增加 MIC GPIO 宏（功能后做） |
| `hardware/carrier/output/` | Gerber / PDF / zip（可 gitignore 大文件，计划里生成） |

SuperMini 排母针序（USB 在下、天线在上，与 voices 一致）：

| 排 | Pad1(USB端) → Pad8(天线端) |
| --- | --- |
| J1 左排 | 5V, GND, 3V3, GPIO4, GPIO3, GPIO2, GPIO1, GPIO0 |
| J2 右排 | GPIO5, GPIO6, GPIO7, GPIO8, GPIO9, GPIO10, GPIO20, GPIO21 |

TFT 排母 J6 丝印顺序：`GND VCC SCL SDA RST DC CS BL`

---

### Task 1: 搭工程骨架并拷贝生成器基础

**Files:**
- Create: `hardware/carrier/gen_board.py`
- Create: `hardware/carrier/carrier.kicad_pro`（最小工程，或从 voices 复制后改名）
- Create: `hardware/carrier/.gitignore`（忽略 `output/jlcpcb/` 中间文件可选）

- [ ] **Step 1: 建目录并从 voices 复制脚本骨架**

```bash
mkdir -p /Users/ming/Desktop/esp32/fished/hardware/carrier
cp /Users/ming/Desktop/esp32/voices/hardware/carrier/gen_board.py \
   /Users/ming/Desktop/esp32/fished/hardware/carrier/gen_board.py
```

- [ ] **Step 2: 改文件头注释与输出路径，清空 voices 专用坐标/网络**

在 `gen_board.py` 顶部改成 fished 说明，并将 `NETS` 先设为：

```python
NETS = {
    1: "+3V3",
    2: "GND",
    3: "SPI_SCK",   # GPIO4
    4: "SPI_MOSI",  # GPIO6
    5: "LCD_RST",   # GPIO3
    6: "LCD_DC",    # GPIO10
    7: "LCD_CS",    # GPIO7
    8: "I2C_SDA",   # GPIO20
    9: "I2C_SCL",   # GPIO21
    10: "BOOT",     # GPIO9
    11: "I2S_SCK",  # GPIO0 MIC
    12: "I2S_WS",   # GPIO1
    13: "I2S_SD",   # GPIO5
}
```

删除 `PIEZO_*`、旧 `UNCONNECTED`、旧 `main()` 零件列表；保留 `parse/dump/load_fp/place/segment/via/zone/...` 工具函数。

板框常量改为：

```python
# 50 x 50 mm board, 2 mm corners. Origin at top-left of outline.
X0, Y0, X1, Y1, CORNER = 0.0, 0.0, 50.0, 50.0, 2.0
```

- [ ] **Step 3: 确认 KiCad 封装库路径存在**

```bash
ls "/Applications/KiCad/KiCad.app/Contents/SharedSupport/footprints/Connector_PinSocket_2.54mm.pretty/PinSocket_1x08_P2.54mm_Vertical.kicad_mod"
```

Expected: 文件存在。若不存在，改 `FP` 为本机实际 SharedSupport 路径。

- [ ] **Step 4: Commit**

```bash
git add hardware/carrier/gen_board.py
git commit -m "chore(carrier): scaffold gen_board from voices for fished PCB"
```

---

### Task 2: 锁定机械坐标（TFT 居中 + ESP 背面）

**Files:**
- Modify: `hardware/carrier/gen_board.py`
- Create: `hardware/carrier/check_layout.py`

- [ ] **Step 1: 写入模块几何常量**

```python
# TFT module outline 44 x 34, centered on 50 x 50 board.
TFT_W, TFT_H = 44.0, 34.0
TFT_X0 = (X0 + X1 - TFT_W) / 2.0   # 3.0
TFT_Y0 = (Y0 + Y1 - TFT_H) / 2.0   # 8.0
TFT_X1, TFT_Y1 = TFT_X0 + TFT_W, TFT_Y0 + TFT_H
# Header along bottom edge of glass module (adjust after physical check).
# 8 pins @ 2.54, centered under module:
TFT_PIN1_X = (X0 + X1) / 2.0 - 3.5 * 2.54
TFT_PIN_Y = TFT_Y1 - 2.5

# ESP on back: 18 x 22.5, USB at bottom, antenna at top.
ESP_W, ESP_H = 18.0, 22.5
ESP_X0 = (X0 + X1 - ESP_W) / 2.0
ESP_Y0 = 4.0
ESP_X1, ESP_Y1 = ESP_X0 + ESP_W, ESP_Y0 + ESP_H
ESP_ROW_L = ESP_X0 + (ESP_W - 15.24) / 2.0
ESP_ROW_R = ESP_ROW_L + 15.24
ESP_PIN1_Y = ESP_Y1 - 2.36   # USB end ≈ same offset as voices
ESP_PIN8_Y = ESP_PIN1_Y - 7 * 2.54

# MIC front-right, 2 rows 7.62 apart.
MIC_C = (43.0, 43.0)
MIC_R = 7.2
MIC_X = MIC_C[0] - 2.54
MIC_ROW_A = MIC_C[1] - 7.62 / 2.0
MIC_ROW_B = MIC_C[1] + 7.62 / 2.0

# AHT20 on back, bottom-left.
AHT_X, AHT_Y = 8.0, 42.0

# External BOOT switch front bottom-left.
BOOT_XY = (6.0, 44.0)

# M2 holes, 2.5 mm from edges.
HOLE_R = 2.5
HOLES = [
    (X0 + HOLE_R, Y0 + HOLE_R),
    (X1 - HOLE_R, Y0 + HOLE_R),
    (X0 + HOLE_R, Y1 - HOLE_R),
    (X1 - HOLE_R, Y1 - HOLE_R),
]

# Antenna keepout near top between ESP rows (back side sensitive).
ANT_X0, ANT_X1 = ESP_ROW_L + 1.0, ESP_ROW_R - 1.0
ANT_Y0, ANT_Y1 = Y0 + 0.4, ESP_PIN8_Y + 1.5
```

说明：TFT 排针相对玻璃的准确边距若实物不是 2.5 mm，只改 `TFT_PIN_Y` / `TFT_PIN1_X`，其余居中公式不动。

- [ ] **Step 2: 写 `check_layout.py`（不依赖 KiCad GUI）**

```python
#!/usr/bin/env python3
"""Geometric assertions for fished carrier constants."""
import importlib.util
from pathlib import Path

p = Path(__file__).with_name("gen_board.py")
spec = importlib.util.spec_from_file_location("gen_board", p)
g = importlib.util.module_from_spec(spec)
spec.loader.exec_module(g)

EPS = 0.05

def near(a, b):
    assert abs(a - b) <= EPS, f"{a} != {b}"

def main():
    near(g.X1 - g.X0, 50.0)
    near(g.Y1 - g.Y0, 50.0)
    near((g.TFT_X0 + g.TFT_X1) / 2, (g.X0 + g.X1) / 2)
    near((g.TFT_Y0 + g.TFT_Y1) / 2, (g.Y0 + g.Y1) / 2)
    near(g.ESP_ROW_R - g.ESP_ROW_L, 15.24)
    near(g.MIC_ROW_B - g.MIC_ROW_A, 7.62)
    near(g.ESP_PIN1_Y - g.ESP_PIN8_Y, 7 * 2.54)
    print("check_layout: OK")

if __name__ == "__main__":
    main()
```

- [ ] **Step 3: 运行校验**

```bash
python3 /Users/ming/Desktop/esp32/fished/hardware/carrier/check_layout.py
```

Expected: `check_layout: OK`

- [ ] **Step 4: Commit**

```bash
git add hardware/carrier/gen_board.py hardware/carrier/check_layout.py
git commit -m "feat(carrier): lock 50x50 centered TFT and module pitches"
```

---

### Task 3: 放置封装并绑定网络

**Files:**
- Modify: `hardware/carrier/gen_board.py`（`main()` 放置逻辑）

- [ ] **Step 1: 实现零件放置**

在 `main()` 中：

- `J1`/`J2`：`PinSocket_1x08`，放在 **B.Cu**（背面）。若 `place()` 默认 F.Cu，增加 `side="B"`：对 footprint 设 `["layer", '"B.Cu"']`，并视需要将旋转设为使 USB 朝 +Y。
- `J6`：`PinSocket_1x08`，正面，TFT；pad→网：
  - 1 GND, 2 +3V3, 3 SPI_SCK, 4 SPI_MOSI, 5 LCD_RST, 6 LCD_DC, 7 LCD_CS, 8 +3V3（BL）
- `J3`/`J4`：MIC 两排 `1x03`，正面；同 voices：`SCK/WS/L-R` 与 `SD/VDD/GND`
- `J5`：AHT20 `1x04`，背面；1 +3V3, 2 GND, 3 I2C_SCL, 4 I2C_SDA（若实物丝印是 VIN GND SCL SDA，则按此；**以模块丝印为准**，与 spec 一致）
- `SW1`：轻触开关封装 `Button_Switch_THT:SW_PUSH_6mm`（若库名不同，用 `lib_search`/`Find` 选 6mm THT）；两脚接 BOOT 与 GND
- 四角 `MountingHole_2.2mm_M2`（或 2.7mm M2.5）

ESP 网络绑定示例：

```python
# J1 left: pads 1..8 = 5V,GND,3V3,IO4,IO3,IO2,IO1,IO0
j1_nets = with_unconnected("J1", {
    "2": (2, "GND"),
    "3": (1, "+3V3"),
    "4": (3, "SPI_SCK"),      # GPIO4
    "5": (5, "LCD_RST"),      # GPIO3
    "7": (12, "I2S_WS"),      # GPIO1
    "8": (11, "I2S_SCK"),     # GPIO0
})
# J2 right: IO5..IO21
j2_nets = with_unconnected("J2", {
    "1": (13, "I2S_SD"),      # GPIO5
    "2": (4, "SPI_MOSI"),     # GPIO6
    "3": (7, "LCD_CS"),       # GPIO7
    "5": (10, "BOOT"),        # GPIO9
    "6": (6, "LCD_DC"),       # GPIO10
    "7": (8, "I2C_SDA"),      # GPIO20
    "8": (9, "I2C_SCL"),      # GPIO21
})
```

未用脚（5V、GPIO2、GPIO8、RX/TX 若存在）进 `UNCONNECTED` 独立网络，保证后续 schematic-parity。

- [ ] **Step 2: 生成空走线板并检查封装数量**

```bash
cd /Users/ming/Desktop/esp32/fished/hardware/carrier && python3 gen_board.py
python3 - <<'PY'
from pathlib import Path
t=Path('carrier.kicad_pcb').read_text()
assert t.count('(footprint') >= 8, t.count('(footprint')
print('footprints', t.count('(footprint'))
PY
```

Expected: 至少 8 个 footprint（两 ESP 排 + TFT + 两 MIC + AHT + SW + 视安装孔是否算 footprint）。

- [ ] **Step 3: Commit**

```bash
git add hardware/carrier/gen_board.py hardware/carrier/carrier.kicad_pcb
git commit -m "feat(carrier): place sockets, BOOT switch, and mounting holes"
```

---

### Task 4: 走线、过孔、地敷铜、丝印与绘图层

**Files:**
- Modify: `hardware/carrier/gen_board.py`

- [ ] **Step 1: 添加信号走线**

规则：

- 屏 SPI：`SPI_SCK`/`SPI_MOSI`/`LCD_*` 从 J6 过孔到背面 J1/J2，尽量短
- I2C：背面 J5 ↔ J2
- BOOT：正面 SW1 ↔ 过孔 ↔ 背面 J2 pad5
- MIC：正面 J3/J4 ↔ 过孔 ↔ J1/J2（GPIO0/1/5）
- `+3V3`/`GND` 靠敷铜 + 少量短线；地不单独蛇形走线
- 天线 keepout 内禁止走线/过孔/焊盘/敷铜

复用 voices 的 `chain`/`via`/`gnd_zone`/`keepout_zone`。

- [ ] **Step 2: 丝印与 Dwgs.User**

- 正面：TFT 引脚名在排母外侧；`BOOT`；MIC 圆 ⌀14.4；板名 `fished`
- 背面：`ESP32-C3`、AHT20 脚名 `VIN GND SCL SDA`
- Dwgs.User：TFT 44×34 矩形、ESP 18×22.5 矩形、MIC 圆

- [ ] **Step 3: 重新生成并跑几何检查**

```bash
python3 gen_board.py && python3 check_layout.py
```

Expected: 两者成功。

- [ ] **Step 4: Commit**

```bash
git add hardware/carrier/gen_board.py hardware/carrier/carrier.kicad_pcb
git commit -m "feat(carrier): route nets, ground pours, silkscreen, keepout"
```

---

### Task 5: 原理图 parity + DRC

**Files:**
- Create/Modify: `hardware/carrier/carrier.kicad_sch`
- Create: `hardware/carrier/carrier.kicad_pro`（若尚未有）

- [ ] **Step 1: 建立与板一致的符号/网络**

可用 KiCad GUI 或脚本；必须包含与 `NETS` 同名的标签，封装引用与板子 `J1`…`SW1` 一致。未用脚用 `No Connect` 或独立 `unconnected-(…)` 网名（与 gen_board 相同字符串）。

- [ ] **Step 2: 跑 DRC**

```bash
cd /Users/ming/Desktop/esp32/fished/hardware/carrier
kicad-cli sch erc --severity-error -o erc.rpt carrier.kicad_sch
kicad-cli pcb drc --refill-zones --schematic-parity --severity-error -o drc.rpt carrier.kicad_pcb
```

Expected: 无 error（warning 需逐条看；天线 keepout、丝印落焊盘等按 voices 同等标准处理）。

- [ ] **Step 3: Commit**

```bash
git add hardware/carrier/carrier.kicad_sch hardware/carrier/carrier.kicad_pro hardware/carrier/erc.rpt hardware/carrier/drc.rpt hardware/carrier/carrier.kicad_pcb
git commit -m "feat(carrier): add schematic and clear ERC/DRC"
```

---

### Task 6: 导出生产文件与外壳尺寸表

**Files:**
- Create: `hardware/enclosure/尺寸表.md`
- Create: `hardware/carrier/output/preview/front.pdf`
- Create: `hardware/carrier/output/fished-carrier-jlcpcb.zip`

- [ ] **Step 1: 导出 Gerber / 钻带 / 预览 PDF**

```bash
cd /Users/ming/Desktop/esp32/fished/hardware/carrier
rm -rf output/jlcpcb && mkdir -p output/jlcpcb output/preview
kicad-cli pcb export gerbers --check-zones -o output/jlcpcb \
  -l F.Cu,B.Cu,F.Mask,B.Mask,F.Silkscreen,B.Silkscreen,Edge.Cuts carrier.kicad_pcb
kicad-cli pcb export drill -o output/jlcpcb --format excellon --drill-origin absolute --excellon-units mm carrier.kicad_pcb
(cd output/jlcpcb && zip -X ../fished-carrier-jlcpcb.zip *)
kicad-cli pcb export pdf --check-zones --mode-single --scale 1 -o output/preview/front.pdf \
  -l F.Cu,F.Mask,F.Silkscreen,Edge.Cuts,Dwgs.User carrier.kicad_pcb
kicad-cli pcb export pdf --check-zones --mode-single --scale 1 -o output/preview/back.pdf \
  -l B.Cu,B.Mask,B.Silkscreen,Edge.Cuts,Dwgs.User carrier.kicad_pcb
```

- [ ] **Step 2: 写 `hardware/enclosure/尺寸表.md`**

必须包含（单位 mm，板坐标与 gen_board 一致）：

- 板框 50×50×1.6，四角 R2，安装孔坐标与孔径
- TFT 外形 44×34 与中心；建议开窗略小于可视区（按实物再减边）
- BOOT 开关中心、建议外壳按键孔径
- MIC 圆心与 ⌀5–6 拾音孔建议
- USB 槽：宽约 10、高约 6，位于底边中心（对准 SuperMini USB）
- 双面插件预估厚度：正面排母+屏、背面排母+ESP，分别给出「板面以上/以下」高度参考（可引用 voices：正面常见总高约 11 mm）

- [ ] **Step 3: 100% 打印对孔自检清单（人手）**

打印 `output/preview/front.pdf` 与 `back.pdf` 于实际尺寸，叠放 TFT / ESP / MIC / AHT20 对孔。记录偏差则只改 `gen_board.py` 常量并回到 Task 2 Step 3。

- [ ] **Step 4: Commit**

```bash
git add hardware/enclosure/尺寸表.md hardware/carrier/output/preview/*.pdf hardware/carrier/output/fished-carrier-jlcpcb.zip
git commit -m "feat(carrier): export JLCPCB zip and enclosure dimensions"
```

---

### Task 7: 固件板级宏（MIC 预留）

**Files:**
- Modify: `main/board_config.h`

- [ ] **Step 1: 增加宏（不接驱动代码）**

在 `board_config.h` 末尾、现有 I2C 定义之后加入：

```c
// INMP441 预留（转接板可空贴；固件尚未启用 I2S）
#define BOARD_MIC_SCK_GPIO 0
#define BOARD_MIC_WS_GPIO 1
#define BOARD_MIC_SD_GPIO 5
```

- [ ] **Step 2: 确认工程仍能配置/编译（不要求功能测试麦克风）**

```bash
source /Users/ming/esp/esp-idf-v5.5.2/export.sh >/dev/null
cd /Users/ming/Desktop/esp32/fished && idf.py build
```

Expected: 编译成功。

- [ ] **Step 3: Commit**

```bash
git add main/board_config.h
git commit -m "feat(board): reserve INMP441 GPIO macros for carrier PCB"
```

---

## Spec coverage checklist

| Spec 项 | Task |
| --- | --- |
| 50×50、TFT 居中 44×34 | Task 2 |
| 正面 TFT/BOOT/MIC，背面 ESP/AHT20 | Task 3 |
| 孔距 2.54 / ESP 15.24 / MIC 7.62 | Task 2–3 |
| 引脚表与 BL→3V3 | Task 3 |
| 地敷铜、天线净空、丝印可读 | Task 4 |
| Gerber + 对孔 PDF | Task 6 |
| 外壳尺寸表 | Task 6 |
| board_config MIC 宏 | Task 7 |
| 不做完整外壳/电池/MIC 固件 | 无对应实现任务（刻意） |

---

## Execution notes

- 改孔位或走线：**只改 `gen_board.py` 再运行**，不要手改 `carrier.kicad_pcb`。
- 背面封装在 KiCad 中层为 `B.Cu`；若 `kicad-cli` 版本对 side 有差异，以 DRC 与 3D/PDF 背面预览为准。
- TFT 排针相对玻璃边距以实物为准，允许只改 `TFT_PIN_Y` / `TFT_PIN1_X`。
