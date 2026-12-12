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


def unconnected_name(ref, pin):
    return f"unconnected-({ref}-Pin_{pin}-Pad{pin})"


# Only pin map. gen_sch labels and the route checker read this table;
# do not copy pin-to-net assignments anywhere else.
PIN_NETS = {
    "J1": {
        "1": unconnected_name("J1", "1"),
        "2": "GND",
        "3": "+3V3",
        "4": "SPI_SCK",
        "5": "LCD_RST",
        "6": unconnected_name("J1", "6"),
        "7": "I2S_WS",
        "8": "I2S_SCK",
    },
    "J2": {
        "1": "I2S_SD",
        "2": "SPI_MOSI",
        "3": "LCD_CS",
        "4": unconnected_name("J2", "4"),
        "5": "BOOT",
        "6": "LCD_DC",
        "7": "I2C_SDA",
        "8": "I2C_SCL",
    },
    "J6": {
        "1": "GND",
        "2": "+3V3",
        "3": "SPI_SCK",
        "4": "SPI_MOSI",
        "5": "LCD_RST",
        "6": "LCD_DC",
        "7": "LCD_CS",
        "8": "+3V3",
    },
    "J3": {
        "1": "I2S_SCK",
        "2": "I2S_WS",
        "3": "GND",
    },
    "J4": {
        "1": "I2S_SD",
        "2": "+3V3",
        "3": "GND",
    },
    "J5": {
        "1": "+3V3",
        "2": "GND",
        "3": "I2C_SCL",
        "4": "I2C_SDA",
    },
    "SW1": {
        "1": "BOOT",
        "2": "GND",
    },
}


def _register_pin_nets():
    """Give each unconnected pin the same net id the PCB already uses."""
    known = set(NETS.values())
    for ref, pins in PIN_NETS.items():
        for pin in sorted(pins, key=lambda n: int(n)):
            name = pins[pin]
            if name.startswith("unconnected-") and name != unconnected_name(ref, pin):
                raise SystemExit(f"{ref} pin {pin} unconnected name must be {unconnected_name(ref, pin)}")
            if name in known:
                continue
            if not name.startswith("unconnected-("):
                raise SystemExit(f"{ref} pin {pin} uses unknown net {name}")
            NETS[len(NETS) + 1] = name
            known.add(name)
    used = {name for pins in PIN_NETS.values() for name in pins.values()}
    if used != set(NETS.values()):
        missing = sorted(set(NETS.values()) - used)
        extra = sorted(used - set(NETS.values()))
        raise SystemExit(f"PIN_NETS does not cover NETS\n missing {missing}\n extra {extra}")


_register_pin_nets()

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

# MIC front-right, 2 rows 7.62 apart. X is left of the earlier 43 mm
# mark so the header courtyard clears MH4.
MIC_C = (40.5, 43.0)
MIC_R = 7.2
MIC_X = MIC_C[0] - 2.54
MIC_ROW_A = MIC_C[1] - 7.62 / 2.0
MIC_ROW_B = MIC_C[1] + 7.62 / 2.0

# AHT20 on back, bottom-left, courtyard clear of the TFT header.
AHT_X, AHT_Y = 4.5, 40.0

# External BOOT switch, top-left. The bottom edge is the TFT header,
# AHT20, and MH3; this corner stays outside the antenna keepout.
BOOT_XY = (6.7, 2.2)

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


def pad_nets(ref):
    """Pad number -> (net code, net name) from PIN_NETS."""
    return {pin: (net_code(name), name) for pin, name in PIN_NETS[ref].items()}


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


TRACK_W = 0.25
VIA_R = 0.4
VIA_HOLE_R = 0.2
COPPER_GAP = 0.2
HOLE_GAP = 0.25


def _clamp(value, lo, hi):
    return max(lo, min(hi, value))


def _point_seg_dist(point, a, b):
    ax, ay = a
    bx, by = b
    px, py = point
    vx, vy = bx - ax, by - ay
    length2 = vx * vx + vy * vy
    if length2 < 1e-12:
        return math.hypot(px - ax, py - ay)
    t = _clamp(((px - ax) * vx + (py - ay) * vy) / length2, 0.0, 1.0)
    return math.hypot(px - (ax + t * vx), py - (ay + t * vy))


def _seg_seg_dist(a, b, c, d):
    def orient(p, q, r):
        return (q[0] - p[0]) * (r[1] - p[1]) - (q[1] - p[1]) * (r[0] - p[0])

    def on_seg(p, q, r):
        return (
            min(p[0], q[0]) - 1e-6 <= r[0] <= max(p[0], q[0]) + 1e-6
            and min(p[1], q[1]) - 1e-6 <= r[1] <= max(p[1], q[1]) + 1e-6
        )

    o1, o2 = orient(a, b, c), orient(a, b, d)
    o3, o4 = orient(c, d, a), orient(c, d, b)
    if o1 * o2 < 0 and o3 * o4 < 0:
        return 0.0
    if abs(o1) < 1e-6 and on_seg(a, b, c):
        return 0.0
    if abs(o2) < 1e-6 and on_seg(a, b, d):
        return 0.0
    if abs(o3) < 1e-6 and on_seg(c, d, a):
        return 0.0
    if abs(o4) < 1e-6 and on_seg(c, d, b):
        return 0.0
    return min(
        _point_seg_dist(a, c, d),
        _point_seg_dist(b, c, d),
        _point_seg_dist(c, a, b),
        _point_seg_dist(d, a, b),
    )


def _hits_keepout(a, b, margin):
    x0, y0, x1, y1 = ANT_X0 - margin, ANT_Y0 - margin, ANT_X1 + margin, ANT_Y1 + margin
    length = math.hypot(b[0] - a[0], b[1] - a[1])
    steps = max(1, int(length / 0.2))
    for i in range(steps + 1):
        t = i / steps
        x = a[0] + (b[0] - a[0]) * t
        y = a[1] + (b[1] - a[1]) * t
        if x0 < x < x1 and y0 < y < y1:
            return True
    return False


def check_routes(segs, via_pts, pads):
    """Reject tracks that short, enter the antenna keepout, or break clearance."""
    problems = []
    half = TRACK_W / 2
    for a, b, net, _layer in segs:
        if _hits_keepout(a, b, half):
            problems.append(f"keepout track {net} {a} -> {b}")
        for pt in (a, b):
            if not (0.65 <= pt[0] <= 49.35 and 0.65 <= pt[1] <= 49.35):
                problems.append(f"edge track {net} at {pt}")
    for pt, net in via_pts:
        if _hits_keepout(pt, pt, VIA_R):
            problems.append(f"keepout via {net} at {pt}")
        if not (1.0 <= pt[0] <= 49.0 and 1.0 <= pt[1] <= 49.0):
            problems.append(f"edge via {net} at {pt}")

    for i, (a, b, net, layer) in enumerate(segs):
        for c, d, other, other_layer in segs[i + 1:]:
            if net == other or layer != other_layer:
                continue
            gap = _seg_seg_dist(a, b, c, d) - TRACK_W
            if gap < COPPER_GAP - 1e-3:
                problems.append(f"track gap {gap:.3f} {net}/{other} {layer}")
        for pt, other in via_pts:
            if net == other:
                continue
            gap = _point_seg_dist(pt, a, b) - half - VIA_R
            if gap < COPPER_GAP - 1e-3:
                problems.append(f"track/via gap {gap:.3f} {net}/{other}")
        for pt, other, copper_r, _hole_r in pads:
            if net == other:
                continue
            gap = _point_seg_dist(pt, a, b) - half - copper_r
            if gap < COPPER_GAP - 1e-3:
                problems.append(f"track/pad gap {gap:.3f} {net}/{other} at {pt}")

    for i, (pt, net) in enumerate(via_pts):
        for other_pt, other in via_pts[i + 1:]:
            if net == other:
                continue
            gap = math.hypot(pt[0] - other_pt[0], pt[1] - other_pt[1]) - 2 * VIA_R
            if gap < COPPER_GAP - 1e-3:
                problems.append(f"via/via gap {gap:.3f} {net}/{other}")
            hole_gap = math.hypot(pt[0] - other_pt[0], pt[1] - other_pt[1]) - 2 * VIA_HOLE_R
            if hole_gap < HOLE_GAP - 1e-3:
                problems.append(f"via hole gap {hole_gap:.3f} {net}/{other}")
        for pad_pt, other, copper_r, hole_r in pads:
            if net == other:
                continue
            dist = math.hypot(pt[0] - pad_pt[0], pt[1] - pad_pt[1])
            if dist - VIA_R - copper_r < COPPER_GAP - 1e-3:
                problems.append(f"via/pad gap {dist - VIA_R - copper_r:.3f} {net}/{other} at {pad_pt}")
            if dist - VIA_HOLE_R - hole_r < HOLE_GAP - 1e-3:
                problems.append(f"via/hole gap {dist - VIA_HOLE_R - hole_r:.3f} {net}/{other} at {pad_pt}")

    if problems:
        preview = "\n".join(problems[:40])
        raise SystemExit(f"{len(problems)} route clearance problems\n{preview}")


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
            *j1[0], j1[1], "J1", "ESP_L", pad_nets("J1"), side="B",
        ),
        place(
            load_fp(lib, sock8),
            *j2[0], j2[1], "J2", "ESP_R", pad_nets("J2"), side="B",
        ),
        place(
            load_fp(lib, sock8),
            *j6[0], j6[1], "J6", "TFT", pad_nets("J6"),
        ),
        place(
            load_fp(lib, sock3),
            *j3[0], j3[1], "J3", "MIC_A", pad_nets("J3"),
        ),
        place(
            load_fp(lib, sock3),
            *j4[0], j4[1], "J4", "MIC_B", pad_nets("J4"),
        ),
        place(
            load_fp(lib, sock4),
            *j5[0], j5[1], "J5", "AHT20", pad_nets("J5"), side="B",
        ),
        place(
            load_fp("Button_Switch_THT", "SW_PUSH_6mm"),
            *BOOT_XY, 0, "SW1", "BOOT", pad_nets("SW1"),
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
    sw1_p1b = pad_xy(BOOT_XY, 0, (6.5, 0.0))
    sw1_p2a = pad_xy(BOOT_XY, 0, (0.0, 4.5))
    sw1_p2b = pad_xy(BOOT_XY, 0, (6.5, 4.5))

    tracks = []
    vias = []
    segs = []
    via_pts = []

    def add_route(pts, net, layer):
        tracks.extend(chain(pts, TRACK_W, net, layer))
        for a, b in zip(pts, pts[1:]):
            if abs(a[0] - b[0]) < 1e-6 and abs(a[1] - b[1]) < 1e-6:
                continue
            segs.append((a, b, net, layer))

    def add_via(pt, net):
        vias.append(via(pt, net))
        via_pts.append((pt, net))

    # Escape J6 on the front, run the bus on the back, and drop to each ESP
    # pad on the front so the vertical lanes do not cut through the headers.
    add_route([j6p[3], (j6p[3][0], 36.8)], "SPI_SCK", "F.Cu")
    add_via((j6p[3][0], 36.8), "SPI_SCK")
    add_route([(j6p[3][0], 36.8), (11.0, 36.8)], "SPI_SCK", "B.Cu")
    add_via((11.0, 36.8), "SPI_SCK")
    add_route([(11.0, 36.8), (11.0, j1p[4][1])], "SPI_SCK", "F.Cu")
    add_via((11.0, j1p[4][1]), "SPI_SCK")
    add_route([(11.0, j1p[4][1]), j1p[4]], "SPI_SCK", "B.Cu")

    add_route([j6p[5], (j6p[5][0], 34.8)], "LCD_RST", "F.Cu")
    add_via((j6p[5][0], 34.8), "LCD_RST")
    add_route([(j6p[5][0], 34.8), (12.6, 34.8)], "LCD_RST", "B.Cu")
    add_via((12.6, 34.8), "LCD_RST")
    add_route([(12.6, 34.8), (12.6, j1p[5][1])], "LCD_RST", "F.Cu")
    add_via((12.6, j1p[5][1]), "LCD_RST")
    add_route([(12.6, j1p[5][1]), j1p[5]], "LCD_RST", "B.Cu")

    add_route([j6p[4], (j6p[4][0], 35.8)], "SPI_MOSI", "F.Cu")
    add_via((j6p[4][0], 35.8), "SPI_MOSI")
    add_route([(j6p[4][0], 35.8), (35.0, 35.8)], "SPI_MOSI", "B.Cu")
    add_via((35.0, 35.8), "SPI_MOSI")
    add_route([(35.0, 35.8), (35.0, j2p[2][1])], "SPI_MOSI", "F.Cu")
    add_via((35.0, j2p[2][1]), "SPI_MOSI")
    add_route([(35.0, j2p[2][1]), j2p[2]], "SPI_MOSI", "B.Cu")

    add_route([j6p[7], (j6p[7][0], 32.8)], "LCD_CS", "F.Cu")
    add_via((j6p[7][0], 32.8), "LCD_CS")
    add_route([(j6p[7][0], 32.8), (36.4, 32.8)], "LCD_CS", "B.Cu")
    add_via((36.4, 32.8), "LCD_CS")
    add_route([(36.4, 32.8), (36.4, j2p[3][1])], "LCD_CS", "F.Cu")
    add_via((36.4, j2p[3][1]), "LCD_CS")
    add_route([(36.4, j2p[3][1]), j2p[3]], "LCD_CS", "B.Cu")

    add_route([j6p[6], (j6p[6][0], 33.8)], "LCD_DC", "F.Cu")
    add_via((j6p[6][0], 33.8), "LCD_DC")
    add_route([(j6p[6][0], 33.8), (37.8, 33.8)], "LCD_DC", "B.Cu")
    add_via((37.8, 33.8), "LCD_DC")
    add_route([(37.8, 33.8), (37.8, j2p[6][1])], "LCD_DC", "F.Cu")
    add_via((37.8, j2p[6][1]), "LCD_DC")
    add_route([(37.8, j2p[6][1]), j2p[6]], "LCD_DC", "B.Cu")

    # I2S escapes the MIC header on opposite sides of the pins so the two
    # nets do not cross, then drops just west of J1, clear of the switch.
    add_route([j3p[1], (j3p[1][0], 37.75), (16.15, 37.75)], "I2S_SCK", "B.Cu")
    add_via((16.15, 37.75), "I2S_SCK")
    add_route([(16.15, 37.75), (16.15, j1p[8][1])], "I2S_SCK", "F.Cu")
    add_via((16.15, j1p[8][1]), "I2S_SCK")
    add_route([(16.15, j1p[8][1]), j1p[8]], "I2S_SCK", "B.Cu")

    # WS crosses the TFT pin gap (between J6 pins 1 and 2) before dropping
    # beside J1, so it never runs down the MIC/TFT pad columns.
    add_route([j3p[2], (j3p[2][0], 40.8), (17.38, 40.8)], "I2S_WS", "B.Cu")
    add_via((17.38, 40.8), "I2S_WS")
    add_route([(17.38, 40.8), (17.38, 27.0)], "I2S_WS", "F.Cu")
    add_via((17.38, 27.0), "I2S_WS")
    add_route([(17.38, 27.0), (15.35, 27.0)], "I2S_WS", "B.Cu")
    add_via((15.35, 27.0), "I2S_WS")
    add_route([(15.35, 27.0), (15.35, j1p[7][1])], "I2S_WS", "F.Cu")
    add_via((15.35, j1p[7][1]), "I2S_WS")
    add_route([(15.35, j1p[7][1]), j1p[7]], "I2S_WS", "B.Cu")

    # I2S_SD stays right of the TFT header so it does not thread the J6 pins.
    add_route([j4p[1], (j4p[1][0], 45.0), (44.8, 45.0)], "I2S_SD", "B.Cu")
    add_via((44.8, 45.0), "I2S_SD")
    add_route([(44.8, 45.0), (44.8, j2p[1][1])], "I2S_SD", "F.Cu")
    add_via((44.8, j2p[1][1]), "I2S_SD")
    add_route([(44.8, j2p[1][1]), j2p[1]], "I2S_SD", "B.Cu")

    # I2C leaves AHT20 south of the pins, then climbs the right edge outside
    # the antenna keepout and the MIC header.
    add_route([j5p[3], (j5p[3][0], 42.8), (45.6, 42.8)], "I2C_SCL", "B.Cu")
    add_via((45.6, 42.8), "I2C_SCL")
    add_route([(45.6, 42.8), (45.6, j2p[8][1])], "I2C_SCL", "F.Cu")
    add_via((45.6, j2p[8][1]), "I2C_SCL")
    add_route([(45.6, j2p[8][1]), j2p[8]], "I2C_SCL", "B.Cu")

    add_route([j5p[4], (j5p[4][0], 41.9), (46.8, 41.9)], "I2C_SDA", "B.Cu")
    add_via((46.8, 41.9), "I2C_SDA")
    add_route([(46.8, 41.9), (46.8, j2p[7][1])], "I2C_SDA", "F.Cu")
    add_via((46.8, j2p[7][1]), "I2C_SDA")
    add_route([(46.8, j2p[7][1]), j2p[7]], "I2C_SDA", "B.Cu")

    # BOOT: tie both switch terminals, drop below the antenna keepout, then
    # cross between J1/J2 pins 6 and 7.
    boot_cross_y = (j1p[6][1] + j1p[7][1]) / 2
    add_route([sw1_boot, sw1_p1b, (14.55, sw1_boot[1]), (14.55, boot_cross_y)], "BOOT", "F.Cu")
    add_via((14.55, boot_cross_y), "BOOT")
    add_route([(14.55, boot_cross_y), (39.2, boot_cross_y)], "BOOT", "B.Cu")
    add_via((39.2, boot_cross_y), "BOOT")
    add_route([(39.2, boot_cross_y), (39.2, j2p[5][1])], "BOOT", "F.Cu")
    add_via((39.2, j2p[5][1]), "BOOT")
    add_route([(39.2, j2p[5][1]), j2p[5]], "BOOT", "B.Cu")
    add_route([sw1_p2a, sw1_p2b], "GND", "F.Cu")

    # +3V3: front rail under the TFT header, back bone to AHT20, front lane
    # at the left edge into J1 pin 3.
    add_route([j6p[2], (j6p[2][0], 41.3), (j6p[8][0], 41.3), j6p[8]], "+3V3", "F.Cu")
    add_route([j4p[2], (j4p[2][0], 44.2), (j6p[8][0], 44.2), (j6p[8][0], 41.3)], "+3V3", "F.Cu")
    add_route([j5p[1], (j5p[1][0], 44.2), (j6p[2][0], 44.2)], "+3V3", "B.Cu")
    add_via((j6p[2][0], 44.2), "+3V3")
    add_route([(j6p[2][0], 44.2), (j6p[2][0], 41.3)], "+3V3", "F.Cu")
    add_route([(j6p[2][0], 44.2), (2.9, 44.2)], "+3V3", "B.Cu")
    add_via((2.9, 44.2), "+3V3")
    add_route([(2.9, 44.2), (2.9, j1p[3][1])], "+3V3", "F.Cu")
    add_via((2.9, j1p[3][1]), "+3V3")
    add_route([(2.9, j1p[3][1]), j1p[3]], "+3V3", "B.Cu")

    for pt in ((24.0, 28.0), (27.0, 18.0), (8.0, 22.0), (42.0, 28.0), (30.0, 26.0)):
        add_via(pt, "GND")

    pads = []

    def add_pads(points, ref, copper_r, hole_r):
        for n, pt in points.items():
            pads.append((pt, PIN_NETS[ref][str(n)], copper_r, hole_r))

    add_pads(j1p, "J1", 0.85, 0.5)
    add_pads(j2p, "J2", 0.85, 0.5)
    add_pads(j6p, "J6", 0.85, 0.5)
    add_pads(j3p, "J3", 0.85, 0.5)
    add_pads(j4p, "J4", 0.85, 0.5)
    add_pads(j5p, "J5", 0.85, 0.5)
    # SW_PUSH_6mm has two copper pads for each pin number.
    pads.append((sw1_boot, PIN_NETS["SW1"]["1"], 1.0, 0.55))
    pads.append((sw1_p1b, PIN_NETS["SW1"]["1"], 1.0, 0.55))
    pads.append((sw1_p2a, PIN_NETS["SW1"]["2"], 1.0, 0.55))
    pads.append((sw1_p2b, PIN_NETS["SW1"]["2"], 1.0, 0.55))
    for hx, hy in HOLES:
        pads.append(((hx, hy), "", 1.1, 1.1))
    check_routes(segs, via_pts, pads)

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
    graphics.append(text("BOOT", 16.2, 3.4, size=0.8))
    # MIC outline stays on Dwgs.User. A ⌀14.4 F.SilkS circle at MIC_C
    # crosses J6 pad 8 and the 50 mm board edge.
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
