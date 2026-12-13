#!/usr/bin/env python3
"""Generate the fished ESP32-C3 carrier PCB from KiCad library footprints.

50×50 mm board for TFT, AHT20, optional INMP441, and external BOOT. USB is
at Y=0. The side-actuated BOOT is centered on Y=50. Layout coordinates and
routing live in this script; re-run after edits instead of hand-editing
carrier.kicad_pcb. Footprint rotation is clockwise (KiCad).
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

# lcdwiki 1.54" IPS module: PCB 32.00 x 43.72 mm, 8 pins on the 32 mm edge.
# The long side goes along X. Along Y the 43.72 mm body cannot sit between
# the rear edge and the side switch (body about Y=43.9). Centered this way
# the outline is X 3.14..46.86, Y 9.00..41.00, inside the 50 mm board.
TFT_LONG, TFT_SHORT = 43.72, 32.00
TFT_W, TFT_H = TFT_LONG, TFT_SHORT
TFT_X0 = (X0 + X1 - TFT_W) / 2.0
TFT_Y0 = (Y0 + Y1 - TFT_H) / 2.0
TFT_X1, TFT_Y1 = TFT_X0 + TFT_W, TFT_Y0 + TFT_H
# Pins centered on the right short edge. Photo shows the row about 3 mm
# in from that edge; the datasheet only fixes the outline.
TFT_PIN_INSET = 3.0
TFT_PIN_X = TFT_X1 - TFT_PIN_INSET
TFT_PIN1_Y = (TFT_Y0 + TFT_Y1) / 2.0 - 3.5 * 2.54

# ESP on the back, alone along the rear edge. USB end is Y=0 so the
# cable leaves the rear wall. Antenna points inward (+Y). A 180° flip
# of the old "USB at the bottom" placement swaps the rows: J1 (5V) is
# the right row, J2 is the left row, pin 1 stays at the USB end.
ESP_W, ESP_H = 18.0, 22.5
ESP_X0 = (X0 + X1 - ESP_W) / 2.0
ESP_Y0 = 0.0
ESP_X1, ESP_Y1 = ESP_X0 + ESP_W, ESP_Y0 + ESP_H
ESP_ROW_L = ESP_X0 + (ESP_W - 15.24) / 2.0   # J2
ESP_ROW_R = ESP_ROW_L + 15.24                # J1, 5V row
ESP_PIN1_Y = ESP_Y0 + 2.36
ESP_PIN8_Y = ESP_PIN1_Y + 7 * 2.54

# MIC on the back, lower left. Y is high enough that the row-B socket
# courtyard clears the routes leaving the TFT header.
MIC_C = (11.5, 31.69)
MIC_R = 7.2
MIC_X = MIC_C[0] - 2.54
MIC_ROW_A = MIC_C[1] - 7.62 / 2.0
MIC_ROW_B = MIC_C[1] + 7.62 / 2.0

# AHT20 on the back, below the screen and right of the side switch.
# The old (38, 34) spot sat on the vertical TFT header.
AHT_X, AHT_Y = 35.2, 46.5

# Right-angle BOOT on the front edge, centered. Rotation 180 points the
# actuator out past Y=50 (the edge nearest the user). Pad 1 is the origin.
BOOT_XY = (27.25, 48.2)
BOOT_ROT = 180

# M2 holes, 2.5 mm from edges.
HOLE_R = 2.5
HOLES = [
    (X0 + HOLE_R, Y0 + HOLE_R),
    (X1 - HOLE_R, Y0 + HOLE_R),
    (X0 + HOLE_R, Y1 - HOLE_R),
    (X1 - HOLE_R, Y1 - HOLE_R),
]

# Antenna keepout just inboard of the ESP antenna, between the rows.
# Clear of pin 8 (pad radius 0.85 mm).
ANT_X0, ANT_X1 = ESP_ROW_L + 1.2, ESP_ROW_R - 1.2
ANT_Y0, ANT_Y1 = ESP_PIN8_Y + 1.3, ESP_Y1 + 3.0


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


def text(msg, x, y, layer="F.SilkS", size=0.8, thick=0.13, mirror=False):
    effects = ["effects", ["font", ["size", str(size), str(size)], ["thickness", str(thick)]]]
    if mirror:
        effects.append(["justify", "mirror"])
    return [
        "gr_text", f'"{msg}"',
        ["at", f"{x:.4f}", f"{y:.4f}", "0"],
        ["layer", f'"{layer}"'],
        ["uuid", f'"{uid()}"'],
        effects,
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
                problems.append(
                    f"track gap {gap:.3f} {net}/{other} {layer} {a}->{b} vs {c}->{d}"
                )
        for pt, other in via_pts:
            if net == other:
                continue
            gap = _point_seg_dist(pt, a, b) - half - VIA_R
            if gap < COPPER_GAP - 1e-3:
                problems.append(f"track/via gap {gap:.3f} {net}/{other} {a}->{b} via {pt}")
        for pt, other, copper_r, _hole_r in pads:
            if net == other:
                continue
            gap = _point_seg_dist(pt, a, b) - half - copper_r
            if gap < COPPER_GAP - 1e-3:
                problems.append(f"track/pad gap {gap:.3f} {net}/{other} {a}->{b} pad {pt}")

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
    # Pin 1 at the USB end, pins increase toward the antenna (+Y).
    j1 = ((ESP_ROW_R, ESP_PIN1_Y), 0)
    j2 = ((ESP_ROW_L, ESP_PIN1_Y), 0)
    # Pin 1 (GND) toward Y=0, pins increase toward the front. Glass is to the left.
    j6 = ((TFT_PIN_X, TFT_PIN1_Y), 0)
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
            *j3[0], j3[1], "J3", "MIC_A", pad_nets("J3"), side="B",
        ),
        place(
            load_fp(lib, sock3),
            *j4[0], j4[1], "J4", "MIC_B", pad_nets("J4"), side="B",
        ),
        place(
            load_fp(lib, sock4),
            *j5[0], j5[1], "J5", "AHT20", pad_nets("J5"), side="B",
        ),
        place(
            load_fp("Button_Switch_THT", "SW_Tactile_SPST_Angled_PTS645Vx58-2LFS"),
            *BOOT_XY, BOOT_ROT, "SW1", "BOOT", pad_nets("SW1"),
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
    sw1 = pad_xy(BOOT_XY, BOOT_ROT, (0.0, 0.0))
    sw2 = pad_xy(BOOT_XY, BOOT_ROT, (4.5, 0.0))
    sw_peg_a = pad_xy(BOOT_XY, BOOT_ROT, (-1.25, 2.49))
    sw_peg_b = pad_xy(BOOT_XY, BOOT_ROT, (5.76, 2.49))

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

    add_route(
        [j4p[1], (10.2, j4p[1][1]), (10.2, 32.75)],
        "I2S_SD", "B.Cu",
    )
    add_via((10.2, 32.75), "I2S_SD")
    add_route(
        [(10.2, 32.75), (5.2, 32.75), (5.2, 4.5), (8.0, 4.5), (8.0, j2p[1][1]), j2p[1]],
        "I2S_SD", "F.Cu",
    )
    # SCL climbs on the back, then crosses the TFT rises on the front.
    add_route(
        [j5p[3], (j5p[3][0], 43.5), (7.2, 43.5), (7.2, 20.3)],
        "I2C_SCL", "B.Cu",
    )
    add_via((7.2, 20.3), "I2C_SCL")
    add_route([(7.2, 20.3), (j2p[8][0], 20.3), j2p[8]], "I2C_SCL", "F.Cu")
    # SDA stays on the back across the 3V3 bus, then enters J2 on the front.
    add_route(
        [j5p[4], (j5p[4][0], 40.0), (12.77, 40.0), (12.77, 18.5)],
        "I2C_SDA", "B.Cu",
    )
    add_via((12.77, 18.5), "I2C_SDA")
    add_route([(12.77, 18.5), (12.77, j2p[7][1]), j2p[7]], "I2C_SDA", "F.Cu")

    # I2S drops on the back, crosses under the keepout on the front, and
    # comes back to the back to enter J1. The front run stays at y<=26.6
    # so it misses the TFT MOSI cross at y=29.
    add_route([j3p[1], (j3p[1][0], 25.85)], "I2S_SCK", "B.Cu")
    add_via((j3p[1][0], 25.85), "I2S_SCK")
    add_route([(j3p[1][0], 25.85), (35.2, 25.85)], "I2S_SCK", "F.Cu")
    add_via((35.2, 25.85), "I2S_SCK")
    add_route([(35.2, 25.85), (35.2, j1p[8][1]), j1p[8]], "I2S_SCK", "B.Cu")
    add_route([j3p[2], (j3p[2][0], 26.60)], "I2S_WS", "B.Cu")
    add_via((j3p[2][0], 26.60), "I2S_WS")
    add_route([(j3p[2][0], 26.60), (36.2, 26.60)], "I2S_WS", "F.Cu")
    add_via((36.2, 26.60), "I2S_WS")
    add_route([(36.2, 26.60), (36.2, j1p[7][1]), j1p[7]], "I2S_WS", "B.Cu")

    # BOOT stays on the back copper so it can cross the front-side lane drops.
    # It leaves the switch to the right, passes under the pegs, then runs
    # down the left edge and into J2 pin 5.
    add_route(
        [sw1, (33.0, sw1[1]), (33.0, 44.0), (4.1, 44.0), (4.1, j2p[5][1]), j2p[5]],
        "BOOT", "B.Cu",
    )
    # TFT header is vertical. SCK is on the front, RST on the back, so the
    # two rises into J1 can pass each other. MOSI crosses on the front at
    # y=29 (under the keepout, above the I2S front run). DC and CS cross
    # on the back, DC stopping short of CS's left rise.
    add_route(
        [j6p[3], (42.55, j6p[3][1]), (42.55, j1p[4][1]), j1p[4]],
        "SPI_SCK", "F.Cu",
    )
    add_route(
        [j6p[5], (41.6, j6p[5][1]), (41.6, j1p[5][1]), j1p[5]],
        "LCD_RST", "B.Cu",
    )
    add_route(
        [j6p[4], (38.5, j6p[4][1]), (38.5, 34.0), (2.6, 34.0)],
        "SPI_MOSI", "F.Cu",
    )
    add_via((2.6, 34.0), "SPI_MOSI")
    add_route([(2.6, 34.0), (2.6, j2p[2][1]), j2p[2]], "SPI_MOSI", "B.Cu")
    add_route([j6p[6], (41.2, j6p[6][1]), (41.2, 33.0)], "LCD_DC", "F.Cu")
    add_via((41.2, 33.0), "LCD_DC")
    add_route([(41.2, 33.0), (15.3, 33.0), (15.3, 16.2)], "LCD_DC", "B.Cu")
    add_via((15.3, 16.2), "LCD_DC")
    add_route([(15.3, 16.2), (15.3, j2p[6][1]), j2p[6]], "LCD_DC", "F.Cu")
    # The long cross is on the back so it can pass MOSI. The drop into J2
    # returns to the front so it can pass BOOT.
    add_route([j6p[7], (42.3, j6p[7][1]), (42.3, 31.8)], "LCD_CS", "F.Cu")
    add_via((42.3, 31.8), "LCD_CS")
    add_route([(42.3, 31.8), (16.15, 31.8), (16.15, 13.8)], "LCD_CS", "B.Cu")
    add_via((16.15, 13.8), "LCD_CS")
    add_route([(16.15, 13.8), (16.15, j2p[3][1]), j2p[3]], "LCD_CS", "F.Cu")

    # 3V3 stays right of the header, joins the front bus, and climbs to J1.
    v3_x = 46.2
    v3_y = 42.6
    add_route([j6p[2], (v3_x, j6p[2][1]), (v3_x, v3_y)], "+3V3", "F.Cu")
    add_route([j6p[8], (v3_x, j6p[8][1]), (v3_x, v3_y)], "+3V3", "F.Cu")
    add_route([(v3_x, v3_y), (j4p[2][0], v3_y)], "+3V3", "F.Cu")
    add_via((j4p[2][0], v3_y), "+3V3")
    add_route([(j4p[2][0], v3_y), j4p[2]], "+3V3", "B.Cu")
    add_route([j5p[1], (j5p[1][0], v3_y), (v3_x, v3_y)], "+3V3", "F.Cu")
    add_route([(v3_x, v3_y), (v3_x, j1p[3][1]), j1p[3]], "+3V3", "F.Cu")
    add_via((45.4, j6p[1][1]), "GND")
    add_route([j6p[1], (45.4, j6p[1][1])], "GND", "F.Cu")
    add_via((24.0, 45.2), "GND")
    add_route([sw2, (24.0, sw2[1]), (24.0, 45.2)], "GND", "B.Cu")
    for pt in ((12.0, 23.5), (33.5, 23.5), (10.0, 46.0), (48.0, 38.0)):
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
    pads.append((sw1, PIN_NETS["SW1"]["1"], 0.875, 0.5))
    pads.append((sw2, PIN_NETS["SW1"]["2"], 0.875, 0.5))
    pads.append((sw_peg_a, "", 1.05, 0.65))
    pads.append((sw_peg_b, "", 1.05, 0.65))
    for hx, hy in HOLES:
        pads.append(((hx, hy), "", 1.1, 1.1))
    check_routes(segs, via_pts, pads)

    graphics = []
    graphics += rounded_rect(X0, Y0, X1, Y1, CORNER, "Edge.Cuts")

    graphics += rect((TFT_X0, TFT_Y0), (TFT_X1, TFT_Y1), "Dwgs.User")
    graphics += rect((ESP_X0, ESP_Y0), (ESP_X1, ESP_Y1), "Dwgs.User")
    graphics.append(circle(MIC_C, MIC_R, "Dwgs.User"))
    graphics.append(text("ANT", (ANT_X0 + ANT_X1) / 2, (ANT_Y0 + ANT_Y1) / 2, layer="Dwgs.User", size=0.8))
    graphics.append(text("USB", (ESP_X0 + ESP_X1) / 2, 4.0, size=1.0))

    for n, name in enumerate(
        ["GND", "VCC", "SCL", "SDA", "RST", "DC", "CS", "BL"], start=1
    ):
        graphics.append(text(name, j6p[n][0] + 3.6, j6p[n][1], size=0.8, thick=0.12))
    # Inboard of the side switch. The actuator is past Y=50; the body silk
    # reaches about Y=43.9, so the label sits just inside that.
    graphics.append(text("BOOT", 25.0, 43.2, size=0.8))
    graphics.append(text("fished", 40.0, 4.2, size=1.0, thick=0.15))

    graphics.append(text(
        "ESP32-C3", (ESP_X0 + ESP_X1) / 2, ESP_Y1 - 3.0,
        layer="B.SilkS", size=1.0, mirror=True,
    ))
    for n, name in enumerate(["3V3", "GND", "SCL", "SDA"], start=1):
        graphics.append(
            text(name, j5p[n][0], j5p[n][1] + 2.2, layer="B.SilkS", size=0.8, thick=0.12, mirror=True)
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
