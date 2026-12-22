#!/usr/bin/env python3
"""Open the MPU escape, then place the ground and regulator vias with clearance checks."""

import math

import pcbnew

PCB = "/Users/ming/Desktop/esp32/fished/hardware/prism-s3/prism-s3/prism-s3.kicad_pcb"
CLEAR = 0.20
TRACK = 0.25
VIA_R = 0.30


def mm(v):
    return pcbnew.FromMM(v)


def pad_boxes(board):
    boxes = []
    for fp in board.GetFootprints():
        for pad in fp.Pads():
            bb = pad.GetBoundingBox()
            boxes.append((pad.GetNetname(), bb.GetLeft() / 1e6, bb.GetTop() / 1e6, bb.GetRight() / 1e6, bb.GetBottom() / 1e6))
    return boxes


def copper(board):
    tracks, vias = [], []
    for item in board.GetTracks():
        if item.GetClass() == "PCB_VIA":
            p = item.GetPosition()
            vias.append((item.GetNetname(), p.x / 1e6, p.y / 1e6, item.GetWidth(pcbnew.B_Cu) / 2e6))
        else:
            s, e = item.GetStart(), item.GetEnd()
            tracks.append((item.GetNetname(), item.GetLayer(), s.x / 1e6, s.y / 1e6, e.x / 1e6, e.y / 1e6, item.GetWidth() / 1e6))
    return tracks, vias


def seg_dist(px, py, x1, y1, x2, y2):
    dx, dy = x2 - x1, y2 - y1
    if dx == 0 and dy == 0:
        return math.hypot(px - x1, py - y1)
    t = max(0.0, min(1.0, ((px - x1) * dx + (py - y1) * dy) / (dx * dx + dy * dy)))
    return math.hypot(px - (x1 + t * dx), py - (y1 + t * dy))


def blocked(net, x, y, radius, layer, boxes, tracks, vias):
    if not (0.7 < x < 49.3 and 0.7 < y < 49.3):
        return True
    for n, left, top, right, bot in boxes:
        if n == net:
            continue
        if left - radius - CLEAR < x < right + radius + CLEAR and top - radius - CLEAR < y < bot + radius + CLEAR:
            return True
    for n, ly, x1, y1, x2, y2, w in tracks:
        if n == net or (layer is not None and ly != layer):
            continue
        if seg_dist(x, y, x1, y1, x2, y2) < w / 2 + radius + CLEAR:
            return True
    for n, vx, vy, vr in vias:
        if n == net:
            continue
        if math.hypot(vx - x, vy - y) < vr + radius + CLEAR:
            return True
    return False


def path_clear(net, pts, layer, boxes, tracks, vias):
    for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
        steps = max(2, int(math.hypot(x2 - x1, y2 - y1) / 0.05))
        for i in range(steps + 1):
            t = i / steps
            # The first fraction of an escape is still inside its own pad.
            if t < 0.08 and (x1, y1) == pts[0]:
                continue
            if blocked(net, x1 + (x2 - x1) * t, y1 + (y2 - y1) * t, TRACK / 2, layer, boxes, tracks, vias):
                return False
    return True


def add_track(board, net, layer, x1, y1, x2, y2):
    tr = pcbnew.PCB_TRACK(board)
    tr.SetStart(pcbnew.VECTOR2I(mm(x1), mm(y1)))
    tr.SetEnd(pcbnew.VECTOR2I(mm(x2), mm(y2)))
    tr.SetWidth(mm(TRACK))
    tr.SetLayer(layer)
    tr.SetNet(board.FindNet(net))
    board.Add(tr)


def add_via(board, net, x, y):
    via = pcbnew.PCB_VIA(board)
    via.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y)))
    via.SetWidth(mm(0.60))
    via.SetDrill(mm(0.30))
    via.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu)
    via.SetNet(board.FindNet(net))
    board.Add(via)


def main():
    board = pcbnew.LoadBoard(PCB)
    c12 = board.FindFootprintByReference("C12")
    c12.SetPosition(pcbnew.VECTOR2I(mm(33.0), mm(27.6)))
    pads = {pad.GetNumber(): (pad.GetPosition().x / 1e6, pad.GetPosition().y / 1e6) for pad in c12.Pads()}
    add_track(board, "MPU_CPOUT", pcbnew.B_Cu, pads["1"][0], pads["1"][1], 33.95, 27.2335)

    doomed = []
    for item in list(board.GetTracks()):
        if item.GetClass() == "PCB_VIA":
            p = item.GetPosition()
            if item.GetNetname() == "MPU_REGOUT" and abs(p.x / 1e6 - 33.0125) < 0.02 and abs(p.y / 1e6 - 24.8965) < 0.02:
                doomed.append(item)
            continue
        if item.GetNetname() != "MPU_REGOUT":
            continue
        s, e = item.GetStart(), item.GetEnd()
        if any(abs(x / 1e6 - 33.0125) < 0.02 and abs(y / 1e6 - 24.8965) < 0.02 for x, y in ((s.x, s.y), (e.x, e.y))):
            doomed.append(item)
    for item in doomed:
        board.Delete(item)

    boxes, (tracks, vias) = pad_boxes(board), copper(board)
    gnd = None
    for y in [25.55 + i * 0.05 for i in range(0, 12)]:
        for x in [34.20 + i * 0.05 for i in range(0, 10)]:
            path = [(33.25, 23.95), (33.25, 25.30), (x, 25.30), (x, y)]
            if blocked("GND", x, y, VIA_R, None, boxes, tracks, vias):
                continue
            if path_clear("GND", path, pcbnew.B_Cu, boxes, tracks, vias):
                gnd = (x, y, path)
                break
        if gnd:
            break
    if gnd is None:
        raise SystemExit("no GND via")
    gx, gy, path = gnd
    for a, b in zip(path, path[1:]):
        add_track(board, "GND", pcbnew.B_Cu, a[0], a[1], b[0], b[1])
    add_via(board, "GND", gx, gy)
    print("GND", gx, gy)

    boxes, (tracks, vias) = pad_boxes(board), copper(board)
    reg = None
    for y in [25.70 + i * 0.05 for i in range(0, 16)]:
        for x in [32.15 + i * 0.05 for i in range(0, 14)]:
            if blocked("MPU_REGOUT", x, y, VIA_R, None, boxes, tracks, vias):
                continue
            b_paths = (
                [(32.75, 24.634), (32.75, y), (x, y)],
                [(32.75, 24.634), (x, 24.634), (x, y)],
            )
            b_path = next((p for p in b_paths if path_clear("MPU_REGOUT", p, pcbnew.B_Cu, boxes, tracks, vias)), None)
            if b_path is None:
                continue
            f_paths = (
                [(x, y), (34.5816, y), (34.5816, 26.4656)],
                [(x, y), (x, 26.4656), (34.5816, 26.4656)],
            )
            f_path = next((p for p in f_paths if path_clear("MPU_REGOUT", p, pcbnew.F_Cu, boxes, tracks, vias)), None)
            if f_path is None:
                continue
            reg = (x, y, b_path, f_path)
            break
        if reg:
            break
    if reg is None:
        raise SystemExit("no REGOUT via")
    rx, ry, b_path, f_path = reg
    for a, b in zip(b_path, b_path[1:]):
        add_track(board, "MPU_REGOUT", pcbnew.B_Cu, a[0], a[1], b[0], b[1])
    add_via(board, "MPU_REGOUT", rx, ry)
    for a, b in zip(f_path, f_path[1:]):
        add_track(board, "MPU_REGOUT", pcbnew.F_Cu, a[0], a[1], b[0], b[1])
    print("REGOUT", rx, ry)

    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    board.Save(PCB)
    print("saved")


if __name__ == "__main__":
    main()
