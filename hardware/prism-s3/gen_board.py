#!/usr/bin/env python3
"""Place the prism-s3 board. Routing is added after pad positions are known."""

import heapq
import math
import re
from pathlib import Path

import pcbnew

ROOT = Path(__file__).resolve().parent
NETLIST = ROOT / "prism-s3" / "output" / "netlist.net"
OUT = ROOT / "prism-s3" / "prism-s3.kicad_pcb"
FP = Path("/Applications/KiCad/KiCad.app/Contents/SharedSupport/footprints")

# Front: USB at Y=0, screen header on the right, speaker header below the screen,
# side buttons at Y=50.
# Back: S3 antenna toward the left edge, mic below the screen so the acoustic
# hole is open, AHT20 under the left floor opening, 74AHCT125 beside the amp.
# Optional sensors may be left empty.
PLACES = {
    "J1": ("Connector_USB", "USB_C_Receptacle_GCT_USB4105-xx-A_16P_TopMnt_Horizontal", 25.0, 3.6, 180, "F"),
    "J2": ("Connector_PinHeader_2.54mm", "PinHeader_1x08_P2.54mm_Vertical", 43.86, 16.11, 0, "F"),
    "J3": ("Connector_PinHeader_2.54mm", "PinHeader_1x02_P2.54mm_Vertical", 46.2, 43.6, 0, "F"),
    "SW1": ("Button_Switch_THT", "SW_Tactile_SPST_Angled_PTS645Vx58-2LFS", 27.25, 48.2, 180, "F"),
    "SW2": ("Button_Switch_THT", "SW_Tactile_SPST_Angled_PTS645Vx58-2LFS", 40.5, 48.2, 180, "F"),
    "U1": ("prism-s3", "ESP32-S3-WROOM-1", 13.3, 18.0, 270, "B"),
    "U2": ("Sensor_Audio", "InvenSense_ICS-43434-6_3.5x2.65mm", 5.0, 44.0, 90, "B"),
    "U3": ("Package_SO", "SOIC-8-1EP_3.9x4.9mm_P1.27mm_EP2.41x3.3mm", 34.5, 35.0, 0, "B"),
    "U4": ("Sensor_Motion", "InvenSense_QFN-24_4x4mm_P0.5mm", 33.0, 22.0, 0, "B"),
    "U5": ("Package_DFN_QFN", "DFN-6-1EP_3x3mm_P1mm_EP1.5x2.4mm", 10.5, 40.8, 0, "B"),
    "U6": ("Package_TO_SOT_SMD", "SOT-223-3_TabPin2", 36.0, 10.5, 180, "B"),
    "U7": ("Package_SO", "SOIC-14_3.9x8.7mm_P1.27mm", 18.5, 35.0, 90, "B"),
    "D1": ("LED_SMD", "LED_0805_2012Metric", 36.5, 41.5, 0, "B"),
    "R1": ("Resistor_SMD", "R_0805_2012Metric", 28.4, 9.8, 90, "B"),
    "R2": ("Resistor_SMD", "R_0805_2012Metric", 24.0, 40.5, 0, "B"),
    "R3": ("Resistor_SMD", "R_0805_2012Metric", 33.5, 4.5, 0, "B"),
    "R4": ("Resistor_SMD", "R_0805_2012Metric", 38.5, 4.5, 0, "B"),
    "R5": ("Resistor_SMD", "R_0805_2012Metric", 8.8, 47.3, 0, "B"),
    "R6": ("Resistor_SMD", "R_0805_2012Metric", 28.4, 17.4, 90, "B"),
    "R7": ("Resistor_SMD", "R_0805_2012Metric", 28.4, 21.0, 90, "B"),
    "R8": ("Resistor_SMD", "R_0805_2012Metric", 36.5, 39.2, 0, "B"),
    "R9": ("Resistor_SMD", "R_0805_2012Metric", 29.5, 40.0, 90, "B"),
    "C1": ("Capacitor_SMD", "C_0805_2012Metric", 40.6, 23.4, 90, "B"),
    "C2": ("Capacitor_SMD", "C_0805_2012Metric", 40.4, 16.6, 90, "B"),
    "C3": ("Capacitor_SMD", "C_0805_2012Metric", 28.4, 13.6, 90, "B"),
    "C4": ("Capacitor_SMD", "C_0805_2012Metric", 28.4, 24.6, 90, "B"),
    "C5": ("Capacitor_SMD", "C_0805_2012Metric", 28.8, 29.8, 0, "B"),
    "C6": ("Capacitor_SMD", "C_0805_2012Metric", 13.6, 46.8, 0, "B"),
    "C7": ("Capacitor_SMD", "C_1206_3216Metric", 34.5, 30.4, 0, "B"),
    "C8": ("Capacitor_SMD", "C_0805_2012Metric", 39.4, 30.4, 0, "B"),
    "C9": ("Capacitor_SMD", "C_0805_2012Metric", 14.2, 40.8, 90, "B"),
    "C10": ("Capacitor_SMD", "C_0805_2012Metric", 16.6, 40.8, 90, "B"),
    "C11": ("Capacitor_SMD", "C_0805_2012Metric", 37.2, 22.0, 90, "B"),
    "C12": ("Capacitor_SMD", "C_0805_2012Metric", 33.0, 27.6, 0, "B"),
    "C13": ("Capacitor_SMD", "C_0805_2012Metric", 37.6, 17.6, 0, "B"),
    "C14": ("Capacitor_SMD", "C_0805_2012Metric", 18.5, 29.6, 0, "B"),
}


def mm(v):
    return pcbnew.FromMM(v)


def parse_netlist(path):
    text = path.read_text()
    comps = {}
    for ref, value, fp in re.findall(
        r'\(comp\n\s+\(ref "([^"]+)"\)\n\s+\(value "([^"]+)"\)\n\s+\(footprint "([^"]+)"\)',
        text,
    ):
        comps[ref] = (value, fp)
    nets = {}
    for name, body in re.findall(
        r'\(net\n\s+\(code "[^"]+"\)\n\s+\(name "([^"]+)"\)([\s\S]*?)(?=\n\t\t\(net\n|\n\t\)\n)',
        text,
    ):
        for ref, pin in re.findall(r'\(ref "([^"]+)"\)\n\s+\(pin "([^"]+)"\)', body):
            nets.setdefault(ref, {})[pin] = name
    return comps, nets


def add_outline(board):
    pts = [(0, 0), (50, 0), (50, 50), (0, 50), (0, 0)]
    for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
        seg = pcbnew.PCB_SHAPE(board)
        seg.SetShape(pcbnew.SHAPE_T_SEGMENT)
        seg.SetLayer(pcbnew.Edge_Cuts)
        seg.SetStart(pcbnew.VECTOR2I(mm(x1), mm(y1)))
        seg.SetEnd(pcbnew.VECTOR2I(mm(x2), mm(y2)))
        seg.SetWidth(mm(0.1))
        board.Add(seg)


GRID = 0.25
CLEAR = 0.20
TRACK = 0.25
POWER = 0.40
VIA_D = 0.60
VIA_DRILL = 0.30
KEEPOUT = (0.2, 8.6, 7.2, 27.4)


def route_board(board):
    pads = []
    for fp in board.GetFootprints():
        for pad in fp.Pads():
            net = pad.GetNetname()
            pos = pad.GetPosition()
            size = pad.GetSize()
            drill = pad.GetDrillSize()
            npth = pad.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH
            routed = bool(net) and not net.startswith("unconnected") and not npth
            pads.append(
                {
                    "net": net if routed else "__block__",
                    "x": pos.x / 1e6,
                    "y": pos.y / 1e6,
                    "hx": max(size.x / 2e6, drill.x / 2e6),
                    "hy": max(size.y / 2e6, drill.y / 2e6),
                    "th": pad.GetAttribute() == pcbnew.PAD_ATTRIB_PTH or npth,
                    "layer": 0 if fp.GetLayer() == pcbnew.F_Cu or pad.GetAttribute() == pcbnew.PAD_ATTRIB_PTH or npth else 1,
                }
            )

    nets = {}
    for pad in pads:
        if pad["net"] in {"GND", "__block__"}:
            continue
        # USB pads are already tied to inboard vias by the manual escape.
        if pad["net"] in {"USB_D+", "USB_D-", "CC1", "CC2", "+5V"} and pad["y"] < 8.0:
            continue
        nets.setdefault(pad["net"], []).append(pad)
    for net, x, y in (
        ("+5V", 30.6, 16.10), ("CC2", 30.6, 15.00), ("USB_D+", 30.6, 13.90), ("USB_D-", 30.6, 12.80),
        ("USB_D+", 30.6, 11.70), ("USB_D-", 30.6, 10.60), ("CC1", 30.6, 9.50), ("+5V", 30.6, 8.40),
    ):
        nets.setdefault(net, []).append({"net": net, "x": x, "y": y, "hx": 0.3, "hy": 0.3, "th": True, "layer": 0})

    tracks = []  # (net, layer, x1, y1, x2, y2, width)
    vias = []
    for item in board.GetTracks():
        if item.GetClass() == "PCB_VIA":
            pos = item.GetPosition()
            vias.append((item.GetNetname(), pos.x / 1e6, pos.y / 1e6))
        else:
            s, e = item.GetStart(), item.GetEnd()
            tracks.append((item.GetNetname(), 0 if item.GetLayer() == pcbnew.F_Cu else 1, s.x / 1e6, s.y / 1e6, e.x / 1e6, e.y / 1e6, item.GetWidth() / 1e6))
    seeded_tracks = len(tracks)
    seeded_vias = len(vias)
    failed = []
    # Local escapes first, then the long buses, then power.
    priority = {
        "USB_D+": 0, "USB_D-": 0, "CC1": 0, "CC2": 0,
        "MPU_CPOUT": 1, "MPU_REGOUT": 1, "LED_A": 1, "IO48": 1,
        "I2S_WS": 2, "I2S_SCK": 2, "I2S_SD": 2, "I2S_DOUT": 2, "I2S_BCLK": 2, "I2S_LRC": 2,
        "AMP_DOUT": 2, "AMP_BCLK": 2, "AMP_LRC": 2, "AMP_CTRL": 2,
        "LCD_SCK": 3, "LCD_MOSI": 3, "LCD_CS": 3, "LCD_DC": 3, "LCD_RST": 3,
        "I2C_SDA": 4, "I2C_SCL": 4, "MPU_INT": 4,
        "EN": 5, "IO0": 5, "SPK+": 5, "SPK-": 5,
        "+5V": 6, "+3V3": 7,
    }
    order = sorted(nets, key=lambda n: (priority.get(n, 5), n))
    for net in order:
        width = 0.30 if net in {"+3V3", "+5V"} else TRACK
        if not route_net(net, nets[net], pads, tracks, vias, width):
            failed.append(net)

    net_items = {board.FindNet(n).GetNetname(): board.FindNet(n) for n in nets}
    for net, layer, x1, y1, x2, y2, width in tracks[seeded_tracks:]:
        tr = pcbnew.PCB_TRACK(board)
        tr.SetStart(pcbnew.VECTOR2I(mm(x1), mm(y1)))
        tr.SetEnd(pcbnew.VECTOR2I(mm(x2), mm(y2)))
        tr.SetWidth(mm(width))
        tr.SetLayer(pcbnew.F_Cu if layer == 0 else pcbnew.B_Cu)
        tr.SetNet(net_items[net])
        board.Add(tr)
    for net, x, y in vias[seeded_vias:]:
        via = pcbnew.PCB_VIA(board)
        via.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y)))
        via.SetWidth(mm(VIA_D))
        via.SetDrill(mm(VIA_DRILL))
        via.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu)
        via.SetNet(net_items[net])
        board.Add(via)
    return failed


def route_net(net, nodes, pads, tracks, vias, width):
    remaining = nodes[1:]
    connected = [nodes[0]]
    leftover = []
    while remaining:
        best = None
        for a in connected:
            for b in remaining:
                d = abs(a["x"] - b["x"]) + abs(a["y"] - b["y"])
                if best is None or d < best[0]:
                    best = (d, a, b)
        _, start, goal = best
        path = astar(net, start, goal, pads, tracks, vias, width)
        if path is None:
            print(f"FAIL {net} {start['x']:.2f},{start['y']:.2f} -> {goal['x']:.2f},{goal['y']:.2f}")
            # Leave this pad for a later pass, and keep connecting the others.
            remaining.remove(goal)
            leftover.append(goal)
            continue
        emit_path(net, path, tracks, vias, width, start, goal)
        connected.append(goal)
        remaining.remove(goal)
    return not leftover


def astar(net, start, goal, pads, tracks, vias, width):
    def cell(x, y):
        return int(round(x / GRID)), int(round(y / GRID))

    sx, sy = cell(start["x"], start["y"])
    gx, gy = cell(goal["x"], goal["y"])
    start_layers = (0, 1) if start["th"] else (start["layer"],)
    goal_layers = (0, 1) if goal["th"] else (goal["layer"],)
    blocked = build_blocked(net, pads, tracks, vias, width)

    def free(layer, ix, iy):
        if ix < 2 or iy < 2 or ix > 198 or iy > 198:
            return False
        x, y = ix * GRID, iy * GRID
        if KEEPOUT[0] - 0.4 <= x <= KEEPOUT[2] + 0.4 and KEEPOUT[1] - 0.4 <= y <= KEEPOUT[3] + 0.4:
            return False
        return (layer, ix, iy) not in blocked

    opens = []
    came = {}
    cost = {}
    for layer in start_layers:
        state = (layer, sx, sy)
        cost[state] = 0
        heapq.heappush(opens, (0, state))
    goals = {(layer, gx, gy) for layer in goal_layers}
    while opens:
        _, state = heapq.heappop(opens)
        if state in goals:
            path = [state]
            while state in came:
                state = came[state]
                path.append(state)
            path.reverse()
            return path
        layer, ix, iy = state
        for nl, nx, ny, step in (
            (layer, ix + 1, iy, 1),
            (layer, ix - 1, iy, 1),
            (layer, ix, iy + 1, 1),
            (layer, ix, iy - 1, 1),
            (1 - layer, ix, iy, 8),
        ):
            if not free(nl, nx, ny) and (nl, nx, ny) not in goals and (nl, nx, ny) not in {(L, sx, sy) for L in start_layers}:
                continue
            if nl != layer and 20.0 <= nx * GRID <= 30.5 and ny * GRID <= 9.2:
                continue
            if nl != layer and not via_clear(nx * GRID, ny * GRID, net, pads, tracks, vias):
                continue
            nxt = (nl, nx, ny)
            new = cost[state] + step
            if new < cost.get(nxt, 1e9):
                cost[nxt] = new
                came[nxt] = state
                heapq.heappush(opens, (new + abs(nx - gx) + abs(ny - gy), nxt))
    return None


def via_clear(x, y, net, pads, tracks, vias):
    need = VIA_D / 2 + CLEAR
    for pad in pads:
        if pad["net"] == net:
            continue
        if abs(pad["x"] - x) < pad["hx"] + need and abs(pad["y"] - y) < pad["hy"] + need:
            return False
    for other, layer, x1, y1, x2, y2, tw in tracks:
        if other == net:
            continue
        if point_seg_dist(x, y, x1, y1, x2, y2) < tw / 2 + need:
            return False
    for other, vx, vy in vias:
        if other == net:
            continue
        if math.hypot(vx - x, vy - y) < VIA_D + CLEAR:
            return False
    if KEEPOUT[0] - 0.5 <= x <= KEEPOUT[2] + 0.5 and KEEPOUT[1] - 0.5 <= y <= KEEPOUT[3] + 0.5:
        return False
    return True


def point_seg_dist(px, py, x1, y1, x2, y2):
    dx, dy = x2 - x1, y2 - y1
    if dx == 0 and dy == 0:
        return math.hypot(px - x1, py - y1)
    t = max(0, min(1, ((px - x1) * dx + (py - y1) * dy) / (dx * dx + dy * dy)))
    return math.hypot(px - (x1 + t * dx), py - (y1 + t * dy))


def build_blocked(net, pads, tracks, vias, width):
    blocked = set()
    margin = CLEAR + width / 2

    def mark_rect(layer, x, y, hx, hy):
        x0 = int(math.floor((x - hx - margin) / GRID))
        x1 = int(math.ceil((x + hx + margin) / GRID))
        y0 = int(math.floor((y - hy - margin) / GRID))
        y1 = int(math.ceil((y + hy + margin) / GRID))
        for ix in range(x0, x1 + 1):
            for iy in range(y0, y1 + 1):
                blocked.add((layer, ix, iy))

    for pad in pads:
        if pad["net"] == net:
            continue
        layers = (0, 1) if pad["th"] else (pad["layer"],)
        for layer in layers:
            mark_rect(layer, pad["x"], pad["y"], pad["hx"], pad["hy"])
    for other, layer, x1, y1, x2, y2, tw in tracks:
        if other == net:
            continue
        steps = max(1, int(math.hypot(x2 - x1, y2 - y1) / GRID))
        for i in range(steps + 1):
            t = i / steps
            mark_rect(layer, x1 + (x2 - x1) * t, y1 + (y2 - y1) * t, tw / 2, tw / 2)
    for other, x, y in vias:
        if other == net:
            continue
        mark_rect(0, x, y, VIA_D / 2, VIA_D / 2)
        mark_rect(1, x, y, VIA_D / 2, VIA_D / 2)
    return blocked


def emit_path(net, path, tracks, vias, width, start, goal):
    # Collapse collinear steps, and drop a via wherever the layer changes.
    pts = [(layer, ix * GRID, iy * GRID) for layer, ix, iy in path]
    if pts:
        pts[0] = (pts[0][0], start["x"], start["y"])
        pts[-1] = (pts[-1][0], goal["x"], goal["y"])
    i = 0
    while i < len(pts) - 1:
        layer, x1, y1 = pts[i]
        j = i + 1
        if pts[j][0] != layer:
            vias.append((net, x1, y1))
            i = j
            continue
        dx = pts[j][1] - x1
        dy = pts[j][2] - y1
        while j + 1 < len(pts) and pts[j + 1][0] == layer and (pts[j + 1][1] - pts[j][1], pts[j + 1][2] - pts[j][2]) == (dx, dy):
            j += 1
        tracks.append((net, layer, x1, y1, pts[j][1], pts[j][2], width))
        i = j


def add_track(board, net, layer, x1, y1, x2, y2, width=TRACK):
    tr = pcbnew.PCB_TRACK(board)
    tr.SetStart(pcbnew.VECTOR2I(mm(x1), mm(y1)))
    tr.SetEnd(pcbnew.VECTOR2I(mm(x2), mm(y2)))
    tr.SetWidth(mm(width))
    tr.SetLayer(layer)
    tr.SetNet(board.FindNet(net))
    board.Add(tr)


def add_via(board, net, x, y):
    via = pcbnew.PCB_VIA(board)
    via.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y)))
    via.SetWidth(mm(VIA_D))
    via.SetDrill(mm(VIA_DRILL))
    via.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu)
    via.SetNet(board.FindNet(net))
    board.Add(via)


def add_manual_usb(board):
    # Each USB pad rises to its own front channel, then runs right to a via column.
    # Left pads use the higher channels so their horizontals pass above the others.
    fanout = [
        ("+5V", 22.60, 16.10),
        ("CC2", 23.25, 15.00),
        ("USB_D+", 24.25, 13.90),
        ("USB_D-", 24.75, 12.80),
        ("USB_D+", 25.25, 11.70),
        ("USB_D-", 25.75, 10.60),
        ("CC1", 26.25, 9.50),
        ("+5V", 27.40, 8.40),
    ]
    for net, x, y in fanout:
        add_track(board, net, pcbnew.F_Cu, x, 7.28, x, y)
        add_track(board, net, pcbnew.F_Cu, x, y, 30.6, y)
        add_via(board, net, 30.6, y)


def collect_route_state(board):
    pads = []
    for fp in board.GetFootprints():
        for pad in fp.Pads():
            net = pad.GetNetname()
            pos = pad.GetPosition()
            size = pad.GetSize()
            drill = pad.GetDrillSize()
            npth = pad.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH
            routed = bool(net) and not net.startswith("unconnected") and not npth
            pads.append(
                {
                    "net": net if routed else "__block__",
                    "x": pos.x / 1e6,
                    "y": pos.y / 1e6,
                    "hx": max(size.x / 2e6, drill.x / 2e6),
                    "hy": max(size.y / 2e6, drill.y / 2e6),
                    "th": pad.GetAttribute() == pcbnew.PAD_ATTRIB_PTH or npth,
                    "layer": 0 if fp.GetLayer() == pcbnew.F_Cu or pad.GetAttribute() == pcbnew.PAD_ATTRIB_PTH or npth else 1,
                }
            )
    tracks = []
    vias = []
    for item in board.GetTracks():
        if item.GetClass() == "PCB_VIA":
            pos = item.GetPosition()
            vias.append((item.GetNetname(), pos.x / 1e6, pos.y / 1e6))
        else:
            s, e = item.GetStart(), item.GetEnd()
            tracks.append((item.GetNetname(), 0 if item.GetLayer() == pcbnew.F_Cu else 1, s.x / 1e6, s.y / 1e6, e.x / 1e6, e.y / 1e6, item.GetWidth() / 1e6))
    return pads, tracks, vias


def finish_routes(board, failed):
    """Retry nets that still have an open pad, using the same maze router."""
    if not failed:
        return failed
    pads, tracks, vias = collect_route_state(board)
    still = []
    for net in failed:
        nodes = [p for p in pads if p["net"] == net]
        for other, x, y in vias:
            if other == net:
                nodes.append({"net": net, "x": x, "y": y, "hx": 0.3, "hy": 0.3, "th": True, "layer": 0})
        if len(nodes) < 2:
            still.append(net)
            continue
        width = 0.30 if net in {"+3V3", "+5V"} else TRACK
        before_t, before_v = len(tracks), len(vias)
        if not route_net(net, nodes, pads, tracks, vias, width):
            still.append(net)
        net_item = board.FindNet(net)
        for n, layer, x1, y1, x2, y2, w in tracks[before_t:]:
            tr = pcbnew.PCB_TRACK(board)
            tr.SetStart(pcbnew.VECTOR2I(mm(x1), mm(y1)))
            tr.SetEnd(pcbnew.VECTOR2I(mm(x2), mm(y2)))
            tr.SetWidth(mm(w))
            tr.SetLayer(pcbnew.F_Cu if layer == 0 else pcbnew.B_Cu)
            tr.SetNet(net_item)
            board.Add(tr)
        for n, x, y in vias[before_v:]:
            via = pcbnew.PCB_VIA(board)
            via.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y)))
            via.SetWidth(mm(VIA_D))
            via.SetDrill(mm(VIA_DRILL))
            via.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu)
            via.SetNet(net_item)
            board.Add(via)
    return still


def stitch_ground(board):
    """Drop a via beside each SMD ground pad so both pours can reach it."""
    pads, tracks, vias = collect_route_state(board)
    for pad in pads:
        if pad["net"] != "GND" or pad["th"]:
            continue
        placed = False
        for radius in (0.9, 1.2, 1.6, 2.0, 2.5):
            for dx, dy in ((radius, 0), (-radius, 0), (0, radius), (0, -radius), (radius, radius), (-radius, radius), (radius, -radius), (-radius, -radius)):
                x, y = pad["x"] + dx, pad["y"] + dy
                if not (1.0 < x < 49.0 and 1.0 < y < 49.0):
                    continue
                if not via_clear(x, y, "GND", pads, tracks, vias):
                    continue
                if not stub_clear(pad, x, y, pads, tracks, vias):
                    continue
                add_via(board, "GND", x, y)
                add_track(board, "GND", pcbnew.B_Cu if pad["layer"] == 1 else pcbnew.F_Cu, pad["x"], pad["y"], x, y, 0.25)
                vias.append(("GND", x, y))
                tracks.append(("GND", pad["layer"], pad["x"], pad["y"], x, y, 0.25))
                placed = True
                break
            if placed:
                break
        if not placed:
            print(f"GND stitch missed {pad['x']:.2f},{pad['y']:.2f}")


def stub_clear(pad, x, y, pads, tracks, vias):
    steps = max(1, int(math.hypot(x - pad["x"], y - pad["y"]) / 0.2))
    for i in range(steps + 1):
        t = i / steps
        px = pad["x"] + (x - pad["x"]) * t
        py = pad["y"] + (y - pad["y"]) * t
        for other in pads:
            if other["net"] == "GND":
                continue
            if abs(other["x"] - px) < other["hx"] + 0.28 and abs(other["y"] - py) < other["hy"] + 0.28:
                return False
        for net, layer, x1, y1, x2, y2, tw in tracks:
            if net == "GND" or layer != pad["layer"]:
                continue
            if point_seg_dist(px, py, x1, y1, x2, y2) < tw / 2 + 0.28:
                return False
        for net, vx, vy in vias:
            if net == "GND":
                continue
            if math.hypot(vx - px, vy - py) < 0.55:
                return False
    return True


def path_clear(net, path, pads, tracks, vias):
    for (x1, y1), (x2, y2) in zip(path, path[1:]):
        steps = max(1, int(math.hypot(x2 - x1, y2 - y1) / 0.2))
        for i in range(steps + 1):
            t = i / steps
            x = x1 + (x2 - x1) * t
            y = y1 + (y2 - y1) * t
            if not (0.6 < x < 49.4 and 0.6 < y < 49.4):
                return False
            if KEEPOUT[0] <= x <= KEEPOUT[2] and KEEPOUT[1] <= y <= KEEPOUT[3]:
                return False
            for n, px, py, hx, hy in pads:
                if n == net:
                    continue
                if abs(px - x) < hx + 0.35 and abs(py - y) < hy + 0.35:
                    return False
            for n, tx1, ty1, tx2, ty2, w in tracks:
                if n == net:
                    continue
                if point_seg_dist(x, y, tx1, ty1, tx2, ty2) < w / 2 + 0.35:
                    return False
            for n, vx, vy in vias:
                if n == net:
                    continue
                if math.hypot(vx - x, vy - y) < 0.65:
                    return False
    return True


def add_ground_zones(board):
    gnd = board.FindNet("GND")
    for layer in (pcbnew.F_Cu, pcbnew.B_Cu):
        zone = pcbnew.ZONE(board)
        zone.SetLayer(layer)
        zone.SetNet(gnd)
        zone.SetLocalClearance(mm(0.25))
        zone.SetMinThickness(mm(0.2))
        zone.SetPadConnection(pcbnew.ZONE_CONNECTION_FULL)
        outline = zone.Outline()
        outline.NewOutline()
        for x, y in ((0.4, 0.4), (49.6, 0.4), (49.6, 49.6), (0.4, 49.6)):
            outline.Append(mm(x), mm(y))
        board.Add(zone)
    filler = pcbnew.ZONE_FILLER(board)
    filler.Fill(board.Zones())


def main():
    comps, pad_nets = parse_netlist(NETLIST)
    missing = sorted(set(comps) - set(PLACES))
    extra = sorted(set(PLACES) - set(comps))
    if missing or extra:
        raise SystemExit(f"placement mismatch missing={missing} extra={extra}")

    board = pcbnew.BOARD()
    board.SetCopperLayerCount(2)
    settings = board.GetDesignSettings()
    settings.m_MinClearance = mm(0.20)
    settings.m_TrackMinWidth = mm(0.20)
    settings.m_ViasMinSize = mm(0.50)
    settings.m_MinThroughDrill = mm(0.20)
    settings.m_HoleClearance = mm(0.15)
    settings.m_CopperEdgeClearance = mm(0.30)
    default = settings.m_NetSettings.GetDefaultNetclass()
    default.SetClearance(mm(0.20))
    default.SetTrackWidth(mm(0.25))
    default.SetViaDiameter(mm(0.60))
    default.SetViaDrill(mm(0.30))
    net_items = {}
    for ref_nets in pad_nets.values():
        for name in ref_nets.values():
            if name not in net_items:
                item = pcbnew.NETINFO_ITEM(board, name)
                board.Add(item)
                net_items[name] = item

    for ref, (lib, name, x, y, rot, side) in PLACES.items():
        pretty = ROOT / "prism-s3" / "prism-s3.pretty" if lib == "prism-s3" else FP / f"{lib}.pretty"
        fp = pcbnew.FootprintLoad(str(pretty), name)
        if fp is None:
            raise SystemExit(f"missing footprint {lib}:{name}")
        fp.SetReference(ref)
        fp.SetValue(comps[ref][0])
        fp.SetFPID(pcbnew.LIB_ID(lib, name))
        board.Add(fp)
        fp.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y)))
        fp.SetOrientationDegrees(rot)
        if side == "B":
            fp.Flip(fp.GetPosition(), False)
            fp.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y)))
        for pad in fp.Pads():
            net = pad_nets.get(ref, {}).get(pad.GetNumber())
            if net:
                pad.SetNet(net_items[net])

    add_outline(board)
    keep = pcbnew.ZONE(board)
    keep.SetIsRuleArea(True)
    keep.SetDoNotAllowTracks(True)
    keep.SetDoNotAllowVias(True)
    keep.SetDoNotAllowPads(False)
    keep.SetDoNotAllowZoneFills(True)
    keep.SetDoNotAllowFootprints(False)
    keep.SetLayerSet(pcbnew.LSET.AllCuMask(2))
    outline = keep.Outline()
    outline.NewOutline()
    for x, y in ((0.2, 8.6), (7.2, 8.6), (7.2, 27.4), (0.2, 27.4)):
        outline.Append(mm(x), mm(y))
    board.Add(keep)
    failed = []
    if "--place-only" not in __import__("sys").argv:
        add_manual_usb(board)
        failed = route_board(board)
        failed = finish_routes(board, failed)
        stitch_ground(board)
        add_ground_zones(board)
    board.Save(str(OUT))
    print(f"wrote {OUT}")
    if failed:
        print("UNROUTED", ", ".join(failed))

    # Report same-side courtyard overlaps and parts outside the board.
    items = list(board.GetFootprints())
    for i, a in enumerate(items):
        ba = a.GetCourtyard(a.GetLayer()).BBox() if a.GetCourtyard(a.GetLayer()).OutlineCount() else a.GetBoundingBox(False, False)
        if ba.GetLeft() < 0 or ba.GetTop() < 0 or ba.GetRight() > mm(50) or ba.GetBottom() > mm(50):
            # USB and side switches are allowed to overhang the edge.
            if a.GetReference() not in {"J1", "SW1", "SW2"}:
                print(
                    "OFFBOARD",
                    a.GetReference(),
                    ba.GetLeft() / 1e6,
                    ba.GetTop() / 1e6,
                    ba.GetRight() / 1e6,
                    ba.GetBottom() / 1e6,
                )
        for b in items[i + 1 :]:
            if a.GetLayer() != b.GetLayer():
                continue
            bb = b.GetCourtyard(b.GetLayer()).BBox() if b.GetCourtyard(b.GetLayer()).OutlineCount() else b.GetBoundingBox(False, False)
            if ba.Intersects(bb):
                print("OVERLAP", a.GetReference(), b.GetReference(), a.GetLayerName())

    u1 = board.FindFootprintByReference("U1")
    print("U1 layer", u1.GetLayerName(), "rot", u1.GetOrientationDegrees())
    for pad in u1.Pads():
        if pad.GetNumber() in {"1", "14", "15", "27"}:
            p = pad.GetPosition()
            print("U1 pad", pad.GetNumber(), p.x / 1e6, p.y / 1e6)


if __name__ == "__main__":
    main()
