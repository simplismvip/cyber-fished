#!/usr/bin/env python3
"""Generate the fished ESP32-C3 carrier PCB from KiCad library footprints.

50×50 mm board for TFT, AHT20, optional INMP441, and external BOOT. Layout
coordinates and routing live in this script; re-run after edits instead of
hand-editing carrier.kicad_pcb. Footprint rotation is clockwise (KiCad).
"""

import math
import uuid
from pathlib import Path

FP = Path("/Applications/KiCad/KiCad.app/Contents/SharedSupport/footprints")
OUT = Path(__file__).with_name("carrier.kicad_pcb")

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

UNCONNECTED = {
    "J1": ["1", "6"],
    "J2": ["4"],
}
for _ref, _pins in UNCONNECTED.items():
    for _pin in _pins:
        NETS[len(NETS) + 1] = f"unconnected-({_ref}-Pin_{_pin}-Pad{_pin})"

# 50 x 50 mm board, 2 mm corners. Origin at top-left of outline.
X0, Y0, X1, Y1, CORNER = 0.0, 0.0, 50.0, 50.0, 2.0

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


def uid() -> str:
    return str(uuid.uuid4())


def parse(text: str):
    tokens = []
    i = 0
    while i < len(text):
        c = text[i]
        if c.isspace():
            i += 1
        elif c == "(":
            tokens.append("(")
            i += 1
        elif c == ")":
            tokens.append(")")
            i += 1
        elif c == '"':
            i += 1
            buf = []
            while i < len(text):
                if text[i] == "\\" and i + 1 < len(text):
                    buf.append(text[i + 1])
                    i += 2
                elif text[i] == '"':
                    i += 1
                    break
                else:
                    buf.append(text[i])
                    i += 1
            tokens.append('"' + "".join(buf) + '"')
        else:
            j = i
            while j < len(text) and not text[j].isspace() and text[j] not in "()":
                j += 1
            tokens.append(text[i:j])
            i = j

    def read(k):
        if tokens[k] != "(":
            return tokens[k], k + 1
        k += 1
        items = []
        while tokens[k] != ")":
            item, k = read(k)
            items.append(item)
        return items, k + 1

    tree, pos = read(0)
    if pos != len(tokens):
        raise SystemExit(f"sexp parse ended at {pos}, not {len(tokens)}")
    return tree


def dump(node, indent=0) -> str:
    if not isinstance(node, list):
        return str(node)
    pad = "\t" * indent
    if all(not isinstance(x, list) for x in node):
        return pad + "(" + " ".join(dump(x) for x in node) + ")"
    lines = [pad + "(" + dump(node[0])]
    for child in node[1:]:
        lines.append(dump(child, indent + 1))
    lines.append(pad + ")")
    return "\n".join(lines)


def atom(node) -> str:
    if isinstance(node, list):
        return ""
    return node[1:-1] if node.startswith('"') else node


def ensure_uuid(node):
    if not isinstance(node, list) or not node:
        return
    kinds = {
        "footprint", "property", "fp_line", "fp_text", "fp_arc", "fp_circle",
        "fp_poly", "fp_rect", "pad", "gr_text", "gr_line", "gr_arc",
        "gr_circle", "gr_poly", "segment", "via", "zone",
    }
    if atom(node[0]) in kinds and not any(isinstance(c, list) and atom(c[0]) == "uuid" for c in node):
        node.append(["uuid", f'"{uid()}"'])
    for child in node:
        ensure_uuid(child)


def load_fp(library: str, name: str):
    path = FP / f"{library}.pretty" / f"{name}.kicad_mod"
    tree = parse(path.read_text())
    tree[1] = f'"{library}:{name}"'
    tree[:] = [c for c in tree if not (isinstance(c, list) and atom(c[0]) in {"version", "generator", "generator_version"})]
    # Drop the library 3D model; it is not needed to fabricate the board.
    tree[:] = [c for c in tree if not (isinstance(c, list) and atom(c[0]) == "model")]
    return tree


def set_prop(tree, key, value):
    for child in tree:
        if isinstance(child, list) and atom(child[0]) == "property" and atom(child[1]) == key:
            child[2] = f'"{value}"'


def assign_nets(tree, pad_nets: dict):
    for child in tree:
        if not (isinstance(child, list) and atom(child[0]) == "pad"):
            continue
        number = atom(child[1])
        if number not in pad_nets:
            continue
        code, name = pad_nets[number]
        child.append(["net", str(code), f'"{name}"'])
        child.append(["pinfunction", f'"Pin_{number}"'])
        child.append(["pintype", '"passive"'])


def hide_references(node):
    if isinstance(node, list) and node and atom(node[0]) == "property" and atom(node[1]) == "Reference":
        if not any(isinstance(child, list) and atom(child[0]) == "hide" for child in node):
            node.append(["hide", "yes"])
        return
    if isinstance(node, list):
        for child in node:
            hide_references(child)


def expand_pad_layers(node):
    """Zone fill ignores "*.Cu", so through-hole pads never join the back ground plane."""
    if isinstance(node, list) and node and atom(node[0]) == "layers":
        if any(atom(item) == "*.Cu" for item in node[1:]):
            node[:] = ["layers", '"F.Cu"', '"B.Cu"', '"F.Mask"', '"B.Mask"']
        return
    if isinstance(node, list):
        for child in node:
            expand_pad_layers(child)


def place(tree, x, y, rot, ref, value, pad_nets, side="F"):
    set_prop(tree, "Reference", ref)
    set_prop(tree, "Value", value)
    assign_nets(tree, pad_nets)
    expand_pad_layers(tree)
    hide_references(tree)
    layer_at = 0
    for i, child in enumerate(tree):
        if isinstance(child, list) and atom(child[0]) == "layer":
            layer_at = i
            child[1] = f'"{side}.Cu"'
            break
    tree.insert(layer_at + 1, ["uuid", f'"{uid()}"'])
    tree.insert(layer_at + 2, ["at", f"{x:.4f}", f"{y:.4f}", str(rot)])
    ensure_uuid(tree)
    return tree


def rot(x, y, deg):
    # KiCad footprint angles are clockwise.
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    return (x * c + y * s, -x * s + y * c)


def pad_xy(origin, deg, local):
    rx, ry = rot(local[0], local[1], deg)
    return (origin[0] + rx, origin[1] + ry)


def net_code(net):
    return next(k for k, v in NETS.items() if v == net)


def with_unconnected(ref, nets):
    """Add schematic per-pin nets for pins this board leaves unused."""
    out = dict(nets)
    for pin in UNCONNECTED.get(ref, []):
        name = f"unconnected-({ref}-Pin_{pin}-Pad{pin})"
        out[pin] = (net_code(name), name)
    return out


def segment(a, b, width, net, layer="F.Cu"):
    return [
        "segment",
        ["start", f"{a[0]:.4f}", f"{a[1]:.4f}"],
        ["end", f"{b[0]:.4f}", f"{b[1]:.4f}"],
        ["width", f"{width}"],
        ["layer", f'"{layer}"'],
        ["net", str(net_code(net))],
        ["uuid", f'"{uid()}"'],
    ]


def via(pt, net):
    return [
        "via",
        ["at", f"{pt[0]:.4f}", f"{pt[1]:.4f}"],
        ["size", "0.8"],
        ["drill", "0.4"],
        ["layers", '"F.Cu"', '"B.Cu"'],
        ["net", str(net_code(net))],
        ["uuid", f'"{uid()}"'],
    ]


def chain(points, width, net, layer="F.Cu"):
    return [segment(a, b, width, net, layer) for a, b in zip(points, points[1:])]


def text(msg, x, y, layer="F.SilkS", size=0.8, thick=0.13):
    return [
        "gr_text", f'"{msg}"',
        ["at", f"{x:.4f}", f"{y:.4f}", "0"],
        ["layer", f'"{layer}"'],
        ["uuid", f'"{uid()}"'],
        ["effects", ["font", ["size", str(size), str(size)], ["thickness", str(thick)]]],
    ]


def line(a, b, layer, width=0.12):
    return [
        "gr_line",
        ["start", f"{a[0]:.4f}", f"{a[1]:.4f}"],
        ["end", f"{b[0]:.4f}", f"{b[1]:.4f}"],
        ["stroke", ["width", str(width)], ["type", "solid"]],
        ["layer", f'"{layer}"'],
        ["uuid", f'"{uid()}"'],
    ]


def arc(start, mid, end, layer, width=0.05):
    return [
        "gr_arc",
        ["start", f"{start[0]:.4f}", f"{start[1]:.4f}"],
        ["mid", f"{mid[0]:.4f}", f"{mid[1]:.4f}"],
        ["end", f"{end[0]:.4f}", f"{end[1]:.4f}"],
        ["stroke", ["width", str(width)], ["type", "solid"]],
        ["layer", f'"{layer}"'],
        ["uuid", f'"{uid()}"'],
    ]


def circle(center, radius, layer="F.SilkS"):
    return [
        "gr_circle",
        ["center", f"{center[0]:.4f}", f"{center[1]:.4f}"],
        ["end", f"{center[0] + radius:.4f}", f"{center[1]:.4f}"],
        ["stroke", ["width", "0.12"], ["type", "solid"]],
        ["fill", "none"],
        ["layer", f'"{layer}"'],
        ["uuid", f'"{uid()}"'],
    ]


def rect(a, b, layer, width=0.12):
    pts = [(a[0], a[1]), (b[0], a[1]), (b[0], b[1]), (a[0], b[1])]
    return [line(p, q, layer, width) for p, q in zip(pts, pts[1:] + pts[:1])]


def rounded_rect(x0, y0, x1, y1, r, layer, width=0.05):
    """Outline with rounded corners, clockwise from the top edge."""
    k = r * (1 - math.sqrt(0.5))
    out = [
        line((x0 + r, y0), (x1 - r, y0), layer, width),
        arc((x1 - r, y0), (x1 - k, y0 + k), (x1, y0 + r), layer, width),
        line((x1, y0 + r), (x1, y1 - r), layer, width),
        arc((x1, y1 - r), (x1 - k, y1 - k), (x1 - r, y1), layer, width),
        line((x1 - r, y1), (x0 + r, y1), layer, width),
        arc((x0 + r, y1), (x0 + k, y1 - k), (x0, y1 - r), layer, width),
        line((x0, y1 - r), (x0, y0 + r), layer, width),
        arc((x0, y0 + r), (x0 + k, y0 + k), (x0 + r, y0), layer, width),
    ]
    return out


def rounded_polygon(x0, y0, x1, y1, r, steps=6):
    """Same shape as rounded_rect, as a polygon for zone outlines."""
    pts = []
    corners = [
        (x1 - r, y0 + r, -90),
        (x1 - r, y1 - r, 0),
        (x0 + r, y1 - r, 90),
        (x0 + r, y0 + r, 180),
    ]
    for cx, cy, start in corners:
        for i in range(steps + 1):
            a = math.radians(start + 90 * i / steps)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def pts_node(pts):
    return ["pts"] + [["xy", f"{x:.4f}", f"{y:.4f}"] for x, y in pts]


def header_through_setup(source: str) -> str:
    """Return PCB text through the closing paren of (setup ...), dropping net list and body."""
    marker = "\n\t(setup"
    start = source.find(marker)
    if start == -1:
        raise SystemExit("carrier.kicad_pcb: missing (setup")
    paren = source.rfind("(", 0, start + len(marker))
    depth = 0
    for j in range(paren, len(source)):
        c = source[j]
        if c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
            if depth == 0:
                return source[: j + 1] + "\n"
    raise SystemExit("carrier.kicad_pcb: unclosed (setup")


def gnd_zone(layer, name):
    inset = 0.4
    return [
        "zone",
        ["net", "2"],
        ["net_name", '"GND"'],
        ["layer", f'"{layer}"'],
        ["uuid", f'"{uid()}"'],
        ["name", f'"{name}"'],
        ["hatch", "full", "0.5"],
        ["priority", "0"],
        ["connect_pads", ["clearance", "0.3"]],
        ["min_thickness", "0.25"],
        ["filled_areas_thickness", "no"],
        ["fill", "yes", ["thermal_gap", "0.3"], ["thermal_bridge_width", "0.4"]],
        ["polygon", pts_node(rounded_polygon(X0 + inset, Y0 + inset, X1 - inset, Y1 - inset, CORNER - inset))],
    ]


def keepout_zone():
    return [
        "zone",
        ["net", "0"],
        ["net_name", '""'],
        ["layers", '"F.Cu"', '"B.Cu"'],
        ["uuid", f'"{uid()}"'],
        ["name", '"ANTENNA"'],
        ["hatch", "edge", "0.5"],
        ["priority", "0"],
        ["connect_pads", ["clearance", "0"]],
        ["min_thickness", "0.25"],
        ["filled_areas_thickness", "no"],
        ["keepout",
         ["tracks", "not_allowed"],
         ["vias", "not_allowed"],
         ["pads", "not_allowed"],
         ["copperpour", "not_allowed"]],
        ["fill", ["thermal_gap", "0.5"], ["thermal_bridge_width", "0.5"]],
        ["polygon", pts_node([(ANT_X0, ANT_Y0), (ANT_X1, ANT_Y0), (ANT_X1, ANT_Y1), (ANT_X0, ANT_Y1)])],
    ]


def main():
    j1 = ((ESP_ROW_L, ESP_PIN1_Y), 180)
    j2 = ((ESP_ROW_R, ESP_PIN1_Y), 180)
    j6 = ((TFT_PIN1_X, TFT_PIN_Y), 90)
    j3 = ((MIC_X, MIC_ROW_A), 90)
    j4 = ((MIC_X, MIC_ROW_B), 90)
    j5 = ((AHT_X, AHT_Y), 90)

    sock8 = "PinSocket_1x08_P2.54mm_Vertical"
    sock3 = "PinSocket_1x03_P2.54mm_Vertical"
    sock4 = "PinSocket_1x04_P2.54mm_Vertical"
    lib = "Connector_PinSocket_2.54mm"

    parts = [
        place(
            load_fp(lib, sock8),
            *j1[0], j1[1], "J1", "ESP_L",
            with_unconnected("J1", {
                "2": (2, "GND"),
                "3": (1, "+3V3"),
                "4": (3, "SPI_SCK"),
                "5": (5, "LCD_RST"),
                "7": (12, "I2S_WS"),
                "8": (11, "I2S_SCK"),
            }),
            side="B",
        ),
        place(
            load_fp(lib, sock8),
            *j2[0], j2[1], "J2", "ESP_R",
            with_unconnected("J2", {
                "1": (13, "I2S_SD"),
                "2": (4, "SPI_MOSI"),
                "3": (7, "LCD_CS"),
                "5": (10, "BOOT"),
                "6": (6, "LCD_DC"),
                "7": (8, "I2C_SDA"),
                "8": (9, "I2C_SCL"),
            }),
            side="B",
        ),
        place(
            load_fp(lib, sock8),
            *j6[0], j6[1], "J6", "TFT",
            {
                "1": (2, "GND"),
                "2": (1, "+3V3"),
                "3": (3, "SPI_SCK"),
                "4": (4, "SPI_MOSI"),
                "5": (5, "LCD_RST"),
                "6": (6, "LCD_DC"),
                "7": (7, "LCD_CS"),
                "8": (1, "+3V3"),
            },
        ),
        place(
            load_fp(lib, sock3),
            *j3[0], j3[1], "J3", "MIC_A",
            {"1": (11, "I2S_SCK"), "2": (12, "I2S_WS"), "3": (2, "GND")},
        ),
        place(
            load_fp(lib, sock3),
            *j4[0], j4[1], "J4", "MIC_B",
            {"1": (13, "I2S_SD"), "2": (1, "+3V3"), "3": (2, "GND")},
        ),
        place(
            load_fp(lib, sock4),
            *j5[0], j5[1], "J5", "AHT20",
            {"1": (1, "+3V3"), "2": (2, "GND"), "3": (9, "I2C_SCL"), "4": (8, "I2C_SDA")},
            side="B",
        ),
        place(
            load_fp("Button_Switch_THT", "SW_PUSH_6mm"),
            *BOOT_XY, 0, "SW1", "BOOT",
            {"1": (10, "BOOT"), "2": (2, "GND")},
        ),
    ]
    for i, (hx, hy) in enumerate(HOLES, start=1):
        parts.append(
            place(
                load_fp("MountingHole", "MountingHole_2.2mm_M2"),
                hx, hy, 0, f"MH{i}", "MountingHole_2.2mm_M2",
                {},
            )
        )

    def p(origin_rot, local):
        return pad_xy(origin_rot[0], origin_rot[1], local)

    pin = lambda n: (0.0, (n - 1) * 2.54)
    j1p = {n: p(j1, pin(n)) for n in range(1, 9)}
    j2p = {n: p(j2, pin(n)) for n in range(1, 9)}
    j6p = {n: p(j6, pin(n)) for n in range(1, 9)}
    j3p = {n: p(j3, pin(n)) for n in range(1, 4)}
    j4p = {n: p(j4, pin(n)) for n in range(1, 4)}
    j5p = {n: p(j5, pin(n)) for n in range(1, 5)}
    sw1_boot = pad_xy(BOOT_XY, 0, (0.0, 0.0))

    tracks = []
    vias = []

    # TFT (J6) → ESP headers on back: short front stubs, one via each, direct back links.
    tft_via_y = 37.5
    spi_lcd = [
        (3, j1p[4], "SPI_SCK"),
        (4, j2p[2], "SPI_MOSI"),
        (5, j1p[5], "LCD_RST"),
        (6, j2p[6], "LCD_DC"),
        (7, j2p[3], "LCD_CS"),
    ]
    for j6_n, esp_pt, net in spi_lcd:
        fp = j6p[j6_n]
        vp = (fp[0], tft_via_y)
        tracks += chain([fp, vp], 0.25, net, "F.Cu")
        vias.append(via(vp, net))
        if abs(esp_pt[0] - fp[0]) < 0.01:
            tracks += chain([vp, esp_pt], 0.25, net, "B.Cu")
        else:
            tracks += chain([vp, (esp_pt[0], tft_via_y), esp_pt], 0.25, net, "B.Cu")

    # I2C on back, routed outside the antenna keepout (x > ANT_X1).
    tracks += chain(
        [j5p[3], (33.2, j5p[3][1]), (33.2, j2p[8][1]), j2p[8]],
        0.25, "I2C_SCL", "B.Cu",
    )
    tracks += chain(
        [j5p[4], (34.7, j5p[4][1]), (34.7, j2p[7][1]), j2p[7]],
        0.25, "I2C_SDA", "B.Cu",
    )

    # BOOT: front switch → via → J2 pad 5 on back.
    boot_via = (8.0, 38.0)
    tracks += chain([sw1_boot, (sw1_boot[0], boot_via[1])], 0.25, "BOOT", "F.Cu")
    vias.append(via(boot_via, "BOOT"))
    tracks += chain([boot_via, (j2p[5][0], boot_via[1]), j2p[5]], 0.25, "BOOT", "B.Cu")

    # MIC I2S: front headers → via → J1/J2 on back (west side, clear of ANT_* box).
    mic_via_y = 36.0
    tracks += chain([j3p[1], (j3p[1][0], mic_via_y)], 0.25, "I2S_SCK", "F.Cu")
    vias.append(via((j3p[1][0], mic_via_y), "I2S_SCK"))
    tracks += chain(
        [(j3p[1][0], mic_via_y), (14.0, mic_via_y), (14.0, j1p[8][1]), j1p[8]],
        0.25, "I2S_SCK", "B.Cu",
    )
    tracks += chain([j3p[2], (j3p[2][0], mic_via_y - 0.5)], 0.25, "I2S_WS", "F.Cu")
    vias.append(via((j3p[2][0], mic_via_y - 0.5), "I2S_WS"))
    tracks += chain(
        [(j3p[2][0], mic_via_y - 0.5), (14.5, mic_via_y - 0.5), (14.5, j1p[7][1]), j1p[7]],
        0.25, "I2S_WS", "B.Cu",
    )
    sd_via = (j4p[1][0], 44.5)
    tracks += chain([j4p[1], sd_via], 0.25, "I2S_SD", "F.Cu")
    vias.append(via(sd_via, "I2S_SD"))
    tracks += chain([sd_via, (j2p[1][0], sd_via[1]), j2p[1]], 0.25, "I2S_SD", "B.Cu")

    # +3V3 / GND: pours at pads; stitch planes.
    vias += [
        via(pt, "GND") for pt in [
            (10.0, 25.0), (20.0, 20.0), (25.0, 35.0), (40.0, 35.0),
            (45.0, 25.0), (35.5, 30.0), (17.0, 18.0), (8.0, 25.0),
        ]
    ]

    graphics = []
    graphics += rounded_rect(X0, Y0, X1, Y1, CORNER, "Edge.Cuts")

    graphics += rect((TFT_X0, TFT_Y0), (TFT_X1, TFT_Y1), "Dwgs.User")
    graphics += rect((ESP_X0, ESP_Y0), (ESP_X1, ESP_Y1), "Dwgs.User")
    graphics.append(circle(MIC_C, MIC_R, "Dwgs.User"))
    graphics.append(text("ANT", (ANT_X0 + ANT_X1) / 2, ANT_Y0 + 1.2, layer="Dwgs.User", size=0.8))

    for n, name in enumerate(
        ["GND", "3V3", "SCK", "MOSI", "RST", "DC", "CS", "3V3"], start=1
    ):
        graphics.append(text(name, j6p[n][0], j6p[n][1] + 1.6, size=0.7, thick=0.12))
    graphics.append(text("BOOT", sw1_boot[0] - 0.5, sw1_boot[1] - 3.0, size=0.8))
    graphics.append(circle(MIC_C, MIC_R, "F.SilkS"))
    graphics.append(text("fished", (X0 + X1) / 2, Y0 + 3.0, size=1.2, thick=0.15))

    graphics.append(text("ESP32-C3", (ESP_X0 + ESP_X1) / 2, ESP_Y0 + 2.0, layer="B.SilkS", size=1.0))
    for n, name in enumerate(["VIN", "GND", "SCL", "SDA"], start=1):
        graphics.append(
            text(name, j5p[n][0], j5p[n][1] + 2.2, layer="B.SilkS", size=0.7, thick=0.12)
        )

    zones = [gnd_zone("F.Cu", "GND_F"), gnd_zone("B.Cu", "GND_B"), keepout_zone()]

    source = OUT.read_text()
    header = header_through_setup(source)
    nets = "\n".join(f'\t(net {i} "{name}")' for i, name in NETS.items())
    body = "\n".join(dump(item, 1) for item in parts + tracks + vias + graphics + zones)
    OUT.write_text(header + "\t(net 0 \"\")\n" + nets + "\n" + body + "\n\t(embedded_fonts no)\n)\n")
    print(f"wrote {OUT} ({len(parts)} footprints)")


if __name__ == "__main__":
    main()
