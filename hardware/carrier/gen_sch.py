#!/usr/bin/env python3
"""Generate carrier.kicad_sch so pin nets match gen_board.py.

KiCad schematic-parity DRC compares net names, so unused pads use the same
unconnected-(REF-Pin_N-PadN) strings the board already has. +3V3 and GND are
power symbols; every other net is a global label so the name matches the
board with no sheet-path prefix. Re-run after edits instead
of hand-editing the schematic.
"""

import re
import sys
import uuid
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from gen_board import NETS, PIN_NETS, atom, parse  # noqa: E402

SYM = Path("/Applications/KiCad/KiCad.app/Contents/SharedSupport/symbols")
OUT = Path(__file__).with_name("carrier.kicad_sch")
PRO = Path(__file__).with_name("carrier.kicad_pro")

# Root sheet uuid. carrier.kicad_pro top_level_sheets must use the same value.
SHEET_UUID = "f7c2a9e4-1b6d-4e83-a5c0-8d3f6b1e9a27"

FP8 = "Connector_PinSocket_2.54mm:PinSocket_1x08_P2.54mm_Vertical"
FP4 = "Connector_PinSocket_2.54mm:PinSocket_1x04_P2.54mm_Vertical"
FP3 = "Connector_PinSocket_2.54mm:PinSocket_1x03_P2.54mm_Vertical"
FP_SW = "Button_Switch_THT:SW_Tactile_SPST_Angled_PTS645Vx58-2LFS"
FP_MH = "MountingHole:MountingHole_2.2mm_M2"

POWER = {"+3V3", "GND"}

# Symbol placement only. Pin nets come from gen_board.PIN_NETS.
PARTS = [
    ("J1", "ESP_L", "Connector", "Conn_01x08_Socket", FP8, PIN_NETS["J1"]),
    ("J2", "ESP_R", "Connector", "Conn_01x08_Socket", FP8, PIN_NETS["J2"]),
    ("J6", "TFT", "Connector", "Conn_01x08_Socket", FP8, PIN_NETS["J6"]),
    ("J5", "AHT20", "Connector", "Conn_01x04_Socket", FP4, PIN_NETS["J5"]),
    ("J3", "MIC_A", "Connector", "Conn_01x03_Socket", FP3, PIN_NETS["J3"]),
    ("J4", "MIC_B", "Connector", "Conn_01x03_Socket", FP3, PIN_NETS["J4"]),
    ("SW1", "BOOT", "Switch", "SW_Push", FP_SW, PIN_NETS["SW1"]),
]

HOLES = ["MH1", "MH2", "MH3", "MH4"]

# Left column holds the ESP headers and the BOOT switch. Right column holds
# the modules. Coordinates are millimetres on the 1.27 mm schematic grid.
LEFT_PIN_X = 127.0
RIGHT_PIN_X = 254.0
TOP_Y = 241.3
GAP = 15.24
LABEL_STUB = 5.08
POWER_STUB = 10.16


def uid() -> str:
    return str(uuid.uuid4())


def mm(value) -> str:
    rounded = round(float(value), 4)
    if abs(rounded - round(rounded)) < 1e-6:
        return str(int(round(rounded)))
    return f"{rounded:.4f}".rstrip("0").rstrip(".")


def extract_symbol(text: str, name: str) -> str:
    needle = f'(symbol "{name}"'
    start = 0
    while True:
        i = text.find(needle, start)
        if i < 0:
            raise SystemExit(f"symbol not found: {name}")
        # Library definitions sit at one tab; unit bodies are nested deeper
        # and named Name_0_1, so an exact quoted name is enough.
        if i == 0 or text[i - 1] in "\n\t ":
            return _slice_sexp(text, i)
        start = i + 1


def _slice_sexp(text: str, i: int) -> str:
    depth = 0
    in_str = False
    escape = False
    for j in range(i, len(text)):
        c = text[j]
        if in_str:
            if escape:
                escape = False
            elif c == "\\":
                escape = True
            elif c == '"':
                in_str = False
            continue
        if c == '"':
            in_str = True
        elif c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
            if depth == 0:
                return text[i:j + 1]
    raise SystemExit("unbalanced symbol sexp")


def walk(node, fn):
    if isinstance(node, list):
        fn(node)
        for child in node:
            walk(child, fn)


def pin_geometry(tree):
    pins = {}

    def visit(node):
        if not node or atom(node[0]) != "pin":
            return
        at = next(c for c in node if isinstance(c, list) and atom(c[0]) == "at")
        number = next(c for c in node if isinstance(c, list) and atom(c[0]) == "number")
        pins[atom(number[1])] = (float(atom(at[1])), float(atom(at[2])), atom(node[1]))

    walk(tree, visit)
    return pins


def prop_offset(tree, key):
    for child in tree:
        if isinstance(child, list) and atom(child[0]) == "property" and atom(child[1]) == key:
            at = next(c for c in child if isinstance(c, list) and atom(c[0]) == "at")
            return float(atom(at[1])), float(atom(at[2]))
    return 0.0, 0.0


def load_lib_symbol(library, name):
    text = (SYM / f"{library}.kicad_sym").read_text()
    raw = extract_symbol(text, name)
    prefix = f'(symbol "{name}"'
    if not raw.startswith(prefix):
        raise SystemExit(f"unexpected symbol start for {library}:{name}")
    embedded = f'(symbol "{library}:{name}"' + raw[len(prefix):]
    embedded = "\n".join("\t\t" + line if line else line for line in embedded.splitlines())
    tree = parse(raw)
    return embedded, pin_geometry(tree), prop_offset(tree, "Reference"), prop_offset(tree, "Value")


def fmt_xy(x, y, angle=0) -> str:
    return f"{mm(x)} {mm(y)} {angle}"


class Sheet:
    def __init__(self):
        self.wires = []
        self.labels = []
        self.symbols = []
        self.pwr_n = 0

    def wire(self, x1, y1, x2, y2):
        self.wires.append(
            "\t(wire\n"
            "\t\t(pts\n"
            f"\t\t\t(xy {mm(x1)} {mm(y1)})\n"
            f"\t\t\t(xy {mm(x2)} {mm(y2)})\n"
            "\t\t)\n"
            "\t\t(stroke\n"
            "\t\t\t(width 0)\n"
            "\t\t\t(type solid)\n"
            "\t\t)\n"
            f'\t\t(uuid "{uid()}")\n'
            "\t)"
        )

    def label(self, name, x, y, angle, justify):
        # Global labels keep the net name identical to the PCB. A local label
        # on the root sheet is reported as /NAME and fails schematic parity.
        self.labels.append(
            "\t(global_label\n"
            f'\t\t"{name}"\n'
            "\t\t(shape passive)\n"
            f"\t\t(at {fmt_xy(x, y, angle)})\n"
            "\t\t(effects\n"
            "\t\t\t(font\n"
            "\t\t\t\t(size 1.27 1.27)\n"
            "\t\t\t)\n"
            f"\t\t\t(justify {justify})\n"
            "\t\t)\n"
            f'\t\t(uuid "{uid()}")\n'
            "\t\t(property \"Intersheetrefs\" \"${INTERSHEET_REFS}\"\n"
            f"\t\t\t(at {mm(x)} {mm(y)} 0)\n"
            "\t\t\t(hide yes)\n"
            "\t\t\t(show_name no)\n"
            "\t\t\t(do_not_autoplace no)\n"
            "\t\t\t(effects\n"
            "\t\t\t\t(font\n"
            "\t\t\t\t\t(size 1.27 1.27)\n"
            "\t\t\t\t)\n"
            "\t\t\t)\n"
            "\t\t)\n"
            "\t)"
        )

    def symbol(self, lib_id, x, y, ref, value, footprint, pin_numbers, *,
               hide_ref=False, in_bom=True, in_pos=True, ref_at=None, value_at=None):
        if ref_at is None:
            ref_at = (x, y + 2.54)
        if value_at is None:
            value_at = (x, y - 2.54)
        bom = "yes" if in_bom else "no"
        pos = "yes" if in_pos else "no"
        lines = [
            "\t(symbol",
            f'\t\t(lib_id "{lib_id}")',
            f"\t\t(at {mm(x)} {mm(y)} 0)",
            "\t\t(unit 1)",
            "\t\t(body_style 1)",
            "\t\t(exclude_from_sim no)",
            f"\t\t(in_bom {bom})",
            "\t\t(on_board yes)",
            f"\t\t(in_pos_files {pos})",
            "\t\t(dnp no)",
            f'\t\t(uuid "{uid()}")',
            self._prop("Reference", ref, ref_at, hide=hide_ref),
            self._prop("Value", value, value_at, hide=False),
            self._prop("Footprint", footprint, (x, y), hide=True),
            self._prop("Datasheet", "", (x, y), hide=True),
            self._prop("Description", "", (x, y), hide=True),
        ]
        for number in sorted(pin_numbers, key=lambda n: int(n)):
            lines.append(f'\t\t(pin "{number}"')
            lines.append(f'\t\t\t(uuid "{uid()}")')
            lines.append("\t\t)")
        lines.append("\t\t(instances")
        lines.append('\t\t\t(project ""')
        lines.append(f'\t\t\t\t(path "/{SHEET_UUID}"')
        lines.append(f'\t\t\t\t\t(reference "{ref}")')
        lines.append("\t\t\t\t\t(unit 1)")
        lines.append("\t\t\t\t)")
        lines.append("\t\t\t)")
        lines.append("\t\t)")
        lines.append("\t)")
        self.symbols.append("\n".join(lines))

    def _prop(self, name, value, at, hide):
        hide_line = "\n\t\t\t(hide yes)" if hide else ""
        return (
            f'\t\t(property "{name}" "{value}"\n'
            f"\t\t\t(at {mm(at[0])} {mm(at[1])} 0){hide_line}\n"
            "\t\t\t(show_name no)\n"
            "\t\t\t(do_not_autoplace no)\n"
            "\t\t\t(effects\n"
            "\t\t\t\t(font\n"
            "\t\t\t\t\t(size 1.27 1.27)\n"
            "\t\t\t\t)\n"
            "\t\t\t)\n"
            "\t\t)"
        )

    def power(self, kind, x, y):
        """Place +3V3, GND, or PWR_FLAG. Pin is at the symbol origin."""
        self.pwr_n += 1
        ref = f"#PWR{self.pwr_n:03d}"
        # Rotation 0 mirrors symbol Y, so library offsets are subtracted.
        if kind == "PWR_FLAG":
            lib_id, value = "power:PWR_FLAG", "PWR_FLAG"
            value_at = (x, y - 3.81)
            ref_at = (x, y - 1.905)
        elif kind == "+3V3":
            lib_id, value = "power:+3V3", "+3V3"
            value_at = (x, y - 3.556)
            ref_at = (x, y + 3.81)
        elif kind == "GND":
            lib_id, value = "power:GND", "GND"
            value_at = (x, y + 3.81)
            ref_at = (x, y + 6.35)
        else:
            raise SystemExit(kind)
        self.symbol(
            lib_id, x, y, ref, value, "", ["1"],
            hide_ref=True, in_bom=True, in_pos=True,
            ref_at=ref_at, value_at=value_at,
        )


def pin_world(origin_x, origin_y, local_x, local_y):
    """Schematic rotation 0 mirrors library Y: world = (ox+lx, oy-ly)."""
    return origin_x + local_x, origin_y - local_y


def connect_pin(sheet, net, px, py, local_x):
    sign = -1 if local_x <= 0 else 1
    if net in POWER:
        end = px + sign * POWER_STUB
        sheet.wire(px, py, end, py)
        sheet.power(net, end, py)
        return
    end = px + sign * LABEL_STUB
    sheet.wire(px, py, end, py)
    if sign < 0:
        sheet.label(net, end, py, 180, "right bottom")
    else:
        sheet.label(net, end, py, 0, "left bottom")


def place_parts(sheet, libs):
    columns = {
        "left": ["J1", "J2", "SW1"],
        "right": ["J6", "J5", "J3", "J4"],
    }
    by_ref = {part[0]: part for part in PARTS}
    for column, refs in columns.items():
        pin_x = LEFT_PIN_X if column == "left" else RIGHT_PIN_X
        y_top = TOP_Y
        for ref in refs:
            _ref, value, library, symbol, footprint, nets = by_ref[ref]
            _embedded, pins, ref_off, val_off = libs[(library, symbol)]
            missing = [n for n in nets if n not in pins]
            if missing:
                raise SystemExit(f"{ref} missing pins {missing}")
            extra_passive = [n for n, (_x, _y, kind) in pins.items() if kind != "passive"]
            if extra_passive:
                raise SystemExit(f"{symbol} pins {extra_passive} are not passive")
            # Park the highest file-Y pin on the cursor, then step downward.
            min_local_y = min(p[1] for p in pins.values())
            origin_x = pin_x - pins["1"][0]
            origin_y = y_top + min_local_y
            world = {
                n: pin_world(origin_x, origin_y, p[0], p[1]) for n, p in pins.items()
            }
            sheet.symbol(
                f"{library}:{symbol}",
                origin_x, origin_y, ref, value, footprint, list(pins),
                ref_at=(origin_x + ref_off[0], origin_y - ref_off[1]),
                value_at=(origin_x + val_off[0], origin_y - val_off[1]),
            )
            for number, net in nets.items():
                px, py = world[number]
                connect_pin(sheet, net, px, py, pins[number][0])
            bottom = min(py for _px, py in world.values())
            y_top = bottom - GAP


def place_holes(sheet, libs):
    _embedded, _pins, ref_off, val_off = libs[("Mechanical", "MountingHole")]
    x0, y = 304.8, 40.64
    for i, ref in enumerate(HOLES):
        x = x0 + i * 20.32
        sheet.symbol(
            "Mechanical:MountingHole",
            x, y, ref, "MountingHole_2.2mm_M2", FP_MH, [],
            in_bom=False, in_pos=False,
            ref_at=(x + ref_off[0], y - ref_off[1]),
            value_at=(x + val_off[0], y - val_off[1]),
        )


def place_power_flags(sheet):
    # One driven source for each global power net. Connector pins join these
    # nets through their own +3V3 / GND symbols.
    sheet.power("+3V3", 38.1, 266.7)
    sheet.power("PWR_FLAG", 63.5, 266.7)
    sheet.wire(38.1, 266.7, 63.5, 266.7)
    sheet.power("GND", 38.1, 251.46)
    sheet.power("PWR_FLAG", 63.5, 251.46)
    sheet.wire(38.1, 251.46, 63.5, 251.46)


def check_nets():
    """Compare each schematic pin to PIN_NETS. A swapped pair still shares a name set."""
    schematic = {ref: nets for ref, _value, _lib, _sym, _fp, nets in PARTS}
    if set(schematic) != set(PIN_NETS):
        missing = sorted(set(PIN_NETS) - set(schematic))
        extra = sorted(set(schematic) - set(PIN_NETS))
        raise SystemExit(f"schematic refs != PIN_NETS\n missing {missing}\n extra {extra}")
    problems = []
    for ref, board_pins in PIN_NETS.items():
        sch_pins = schematic[ref]
        pins = set(board_pins) | set(sch_pins)
        for pin in sorted(pins, key=lambda n: int(n)):
            got = sch_pins.get(pin)
            want = board_pins.get(pin)
            if got != want:
                problems.append(f"{ref} pin {pin}: schematic {got!r} != board {want!r}")
    if problems:
        raise SystemExit("pin net mismatch\n" + "\n".join(problems))
    used = {name for pins in schematic.values() for name in pins.values()}
    board = set(NETS.values())
    if used != board:
        raise SystemExit(
            f"net mismatch vs gen_board.NETS\n missing {sorted(board - used)}\n extra {sorted(used - board)}"
        )


def patch_project():
    text = PRO.read_text()
    new, n = re.subn(
        r'("filename": "carrier\.kicad_sch",\n\s*"name": "carrier",\n\s*"uuid": ")[^"]+"',
        rf'\1{SHEET_UUID}"',
        text,
        count=1,
    )
    if n != 1:
        raise SystemExit(f"could not patch schematic uuid in {PRO}")
    if new != text:
        PRO.write_text(new)


def main():
    check_nets()
    needed = [
        ("Connector", "Conn_01x08_Socket"),
        ("Connector", "Conn_01x04_Socket"),
        ("Connector", "Conn_01x03_Socket"),
        ("Switch", "SW_Push"),
        ("Mechanical", "MountingHole"),
        ("power", "+3V3"),
        ("power", "GND"),
        ("power", "PWR_FLAG"),
    ]
    libs = {key: load_lib_symbol(*key) for key in needed}
    for (library, name), (_raw, pins, _r, _v) in libs.items():
        kinds = sorted({kind for _x, _y, kind in pins.values()})
        print(f"{library}:{name} pins={sorted(pins, key=lambda n: int(n)) if pins else []} types={kinds}")

    sheet = Sheet()
    place_power_flags(sheet)
    place_parts(sheet, libs)
    place_holes(sheet, libs)

    lib_body = "\n".join(libs[key][0] for key in needed)
    body = "\n".join(sheet.wires + sheet.labels + sheet.symbols)
    sch = (
        "(kicad_sch\n"
        "\t(version 20260306)\n"
        '\t(generator "eeschema")\n'
        '\t(generator_version "10.0")\n'
        f'\t(uuid "{SHEET_UUID}")\n'
        '\t(paper "A3")\n'
        "\t(lib_symbols\n"
        f"{lib_body}\n"
        "\t)\n"
        f"{body}\n"
        "\t(sheet_instances\n"
        '\t\t(path "/"\n'
        '\t\t\t(page "1")\n'
        "\t\t)\n"
        "\t)\n"
        ")\n"
    )
    OUT.write_text(sch)
    patch_project()
    print(f"wrote {OUT} ({len(sheet.symbols)} symbols, {len(sheet.wires)} wires, {len(sheet.labels)} labels)")


if __name__ == "__main__":
    main()
