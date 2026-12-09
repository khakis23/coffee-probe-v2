"""CoffeeProbe enclosure, parts 2-4: middle shell, high top ("hood") and low top plate.

Layout: enclosure/layout-ideas.html ("Update 2": two heights, controls soldered to the board).

Axes as in battery_tray.py: X across (0 = left, battery-slot side), Y along (0 = back, USB end),
Z up. Z = 0 here is the bottom of the middle shell, which sits on the tray.

    shell       tub on the tray: floor closes the battery bay; the breadboard sits on ribs inside
    top-hood    open-bottom box over the back: screen under its top, ESP32 and thermocouple board below
    top-plate   flat plate over the front: knob and button (soldered to the board) poke through

The hood and the plate each press the board down with two fingers. The probe cable sits in a notch
in the shell's right wall and the hood's wall closes over it. Each part prints with no supports:
shell floor-down, hood and plate top-face-down.

Screws: tray -> shell 4 x M3x20 (from underneath), hood -> shell 4 x M3x20, plate -> shell 4 x M3x10.

Run:  cadpy shell_and_top.py   ->  out/{shell,top-hood,top-plate}.{stl,step}
"""

from pathlib import Path

from build123d import Align, Axis, Box, Cylinder, Pos, Rot, chamfer, export_step, export_stl, fillet

from battery_tray import CORNER_R, IN, L, SCREWS, W, WALL, as_built, box
from fit_card import BOSS_D, BOSS_H, PEG_D, PEG_H, RIM_GAP, RIM_H, RIM_W, SCREEN_BOARD, SCREEN_HOLES, WINDOW

CC = (Align.CENTER, Align.CENTER, Align.MIN)

# --- Measurements: Tyler, 2026-12-09, ruler -------------------------------------------------
BOARD_W = (2 + 1 / 16) * IN  # 52.4  solderable breadboard
BOARD_L = 3.5 * IN  # 88.9
ESP_W, ESP_L = 0.75 * IN, 1.0 * IN  # 19.1 x 25.4, USB-C on a short end, flush with it
ESP_H = (5 / 16) * IN  # 7.9  bottom of the ESP (on the breadboard) to the top of its USB-C port
SCREEN_DEPTH = (6.5 / 16) * IN  # 10.3  pin tips to the top of the glass
BUTTON_CAP = 0.5 * IN  # 12.7  round cap
BUTTON_H = 0.5 * IN  # "just shy of 1/2 in" tall from the board
KNOB_W = (3 / 16) * IN  # 4.8  widest part that pokes through
KNOB_H = (7 / 8) * IN  # 22.2  tall from the board
PROBE_CABLE = 3.0  # "slightly less than 1/8 in"

# --- Guesses ---------------------------------------------------------------------------------
BOARD_T = 1.6  # breadboard thickness (usual)
USBC_PORT_H = 3.2  # USB-C socket height (standard)
USBC_PLUG = (12.3, 6.5)  # cable plug's rubber body (typical)

# Parts soldered to the breadboard can only sit on its 0.1 in (2.54 mm) hole grid, and where that
# grid starts relative to the board's edge isn't known: up to half a pitch (1.27 mm) off in X and
# in Y, so 1.8 mm on the diagonal. The board itself can shift ~0.5 mm in its pocket, and printed
# holes come out ~0.15 mm small on the radius. Openings allow for all of it (review 2026-12-09).
GRID_HALF = 1.27
BOARD_PLAY = 0.6  # board front stop gap; sideways play is 0.46 each side
PRINT_SHRINK = 0.15
ROUND_SLOP = ((GRID_HALF + 0.46) ** 2 + (GRID_HALF + BOARD_PLAY) ** 2) ** 0.5 + PRINT_SHRINK + 0.1  # 2.80, radial
X_SLOP = GRID_HALF + 0.46 + PRINT_SHRINK + 0.1  # 1.98, sideways only, for the USB-C opening
USBC_HOLE = (USBC_PLUG[0] + 2 * X_SLOP, 8.5)  # 16.3 wide; height isn't grid-dependent

# --- Design ----------------------------------------------------------------------------------
FLOOR = 2.0
TOP_T = 2.5  # hood top and plate thickness
UNDER = 5.5  # room under the breadboard for solder joints and wires
LOW_ABOVE = 10.0  # plate top above the board top: button cap pokes out ~2.5 mm
HOOD_CLEAR = 22.0  # board top to the hood's underside: screen (with plugs on its pins) clears everything
HOOD_L = 45.0  # how far the hood reaches from the back

Z_BB = FLOOR + UNDER  # 7.5  board bottom
Z_BT = Z_BB + BOARD_T  # 9.1  board top
Z_LT = Z_BT + LOW_ABOVE  # 19.1 plate top
Z_W = Z_LT - TOP_T  # 16.6 shell wall top = plate and hood bottom
Z_HU = Z_BT + HOOD_CLEAR  # 31.1 hood underside (screen glass touches it)
Z_HT = Z_HU + TOP_T  # 33.6 hood top

BX0 = (W - BOARD_W) / 2  # board left edge, centred across
BY0 = WALL + 0.5  # board back edge, against the back wall (USB-C reaches the outside)

# Where Tyler solders things, from the board's edges (see the layout page):
ESP_X = BX0 + 0.5 * IN  # ESP centred 1/2 in from the left edge, USB-C flush with the back edge
KNOB = (BX0 + 0.5 * IN, BY0 + BOARD_L - 0.75 * IN)  # 1/2 in from left, 3/4 in from front
BUTTON = (BX0 + BOARD_W - 0.5 * IN, BY0 + BOARD_L - 0.75 * IN)  # 1/2 in from right, 3/4 in from front
KNOB_HOLE = round(KNOB_W + 2 * ROUND_SLOP, 1)  # 10.4
BUTTON_HOLE = round(BUTTON_CAP + 2 * ROUND_SLOP, 1)  # 18.3
SCREEN_C = (37.0, 22.0)  # right of centre so the screen's pin plugs miss the ESP, even a grid step off
PROBE_Y = 22.0  # probe cable exits the right wall here; thermocouple board goes nearby
PROBE_SLOT = PROBE_CABLE + 0.4
PROBE_DEPTH = 4.0

USBC_Z = Z_BT + ESP_H - USBC_PORT_H / 2  # port centre height

COL_X = 4.3  # screw columns in the 4.6 mm gaps beside the board
HOOD_COLS = [(COL_X, 12.0), (W - COL_X, 12.0), (COL_X, 38.0), (W - COL_X, 38.0)]
PLATE_COLS = [(COL_X, 55.0), (W - COL_X, 55.0), (COL_X, 86.0), (W - COL_X, 86.0)]
RIB_YS = [4.0, 40.0, 88.0]
FINGER_X = BX0 + 2.2
HOOD_FINGERS = [(FINGER_X, 40.0), (W - FINGER_X, 40.0)]
PLATE_FINGERS = [(FINGER_X, 88.0), (W - FINGER_X, 88.0)]
FINGER = 3.4
M3_PILOT, M3_CLEAR, M3_HEAD = 2.5, 3.4, 6.4
SKIN = 0.4  # thicker than one 0.35 mm layer, so the slicer always keeps it


def cyl(x, y, z0, d, h):
    return Pos(x, y, z0) * Cylinder(d / 2, h, align=CC)


def round_corners(part, corners, r=CORNER_R):
    edges = part.edges().filter_by(Axis.Z).filter_by(
        lambda e: any(abs(e.center().X - x) < 0.01 and abs(e.center().Y - y) < 0.01 for x, y in corners)
    )
    return fillet(edges, r)


USBC_UP = 2.5  # extra room above: the ESP may sit 2.5 mm higher on its header spacer


def usbc_cut(z0, z1):
    w = USBC_HOLE[0]
    return box(ESP_X - w / 2, -1, z0, w, WALL + 1.5, z1 - z0)


def shell():
    s = box(0, 0, 0, W, L, Z_W)
    s = round_corners(s, [(0, 0), (W, 0), (0, L), (W, L)])
    s -= box(WALL, WALL, FLOOR, W - 2 * WALL, L - 2 * WALL, Z_W)

    # tray screws come up from underneath into these bosses; their tops hold the board too
    for x, y in SCREWS:
        s += cyl(x, y, 0, 6.6, Z_BB)  # 6.0 would touch the side walls exactly (bad mesh)

    # ribs under the board's long edges
    for y in RIB_YS:
        s += box(1, y - 2, 0, BX0 + 3.5 - 1, 4, Z_BB)
        s += box(BX0 + BOARD_W - 3.5, y - 2, 0, W - 1 - (BX0 + BOARD_W - 3.5), 4, Z_BB)

    # stops at the front edge, so the board can't slide forward and push the knob and button
    # against their holes (review 2026-12-09)
    stop_y = BY0 + BOARD_L + BOARD_PLAY
    for x in (12.0, 45.0):
        s += box(x - 2, stop_y, 0, 4, L - WALL - stop_y + 0.01, Z_BT + 2.0)

    # screw columns for the hood and the plate
    for x, y in HOOD_COLS + PLATE_COLS:
        x0 = 1.0 if x < W / 2 else W - 6.6
        s += box(x0, y - 3.5, 0, 5.6, 7, Z_W)

    # screw pilots, cut last so no rib or column fills them (review 2026-12-09: the back ribs did)
    for x, y in SCREWS:
        s -= cyl(x, y, -1, M3_PILOT, 1 + 7.0)
    for x, y in HOOD_COLS + PLATE_COLS:
        s -= cyl(x, y, Z_W - 10, M3_PILOT, 11)

    # USB-C opening in the back wall, open at the top (the hood's back wall finishes it)
    s -= usbc_cut(USBC_Z - USBC_HOLE[1] / 2, Z_W + 1)

    # probe-cable notch in the right wall, round-bottomed, open at the top
    zc = Z_W - PROBE_DEPTH + PROBE_SLOT / 2
    s -= box(W - WALL - 1, PROBE_Y - PROBE_SLOT / 2, zc, WALL + 2, PROBE_SLOT, Z_W)
    s -= Pos(W - WALL / 2, PROBE_Y, zc) * Rot(0, 90, 0) * Cylinder(PROBE_SLOT / 2, WALL + 2)
    return s


def top_hood():
    h = box(0, 0, Z_W, W, HOOD_L, Z_HT - Z_W)
    h = round_corners(h, [(0, 0), (W, 0)])
    h -= box(WALL, WALL, Z_W - 1, W - 2 * WALL, HOOD_L - 2 * WALL, Z_HU - Z_W + 1)

    # screen window, bevelled on the outside
    cx, cy = SCREEN_C
    h -= Pos(cx, cy, Z_HU - 1) * Box(WINDOW[0], WINDOW[1], TOP_T + 2, align=CC)
    top_edges = h.edges().filter_by(
        lambda e: abs(e.center().Z - Z_HT) < 0.01
        and abs(e.center().X - cx) < WINDOW[0] / 2 + 0.01
        and abs(e.center().Y - cy) < WINDOW[1] / 2 + 0.01
    )
    h = chamfer(top_edges, 1.0)

    # screen rim, bosses and pegs under the top (same as the fit card)
    inner = SCREEN_BOARD + RIM_GAP
    outer = inner + 2 * RIM_W
    rim = Pos(cx, cy, Z_HU - RIM_H) * Box(outer, outer, RIM_H, align=CC)
    rim -= Pos(cx, cy, Z_HU - RIM_H - 1) * Box(inner, inner, RIM_H + 2, align=CC)
    h += rim
    hp = SCREEN_HOLES / 2
    for dx in (-hp, hp):
        for dy in (-hp, hp):
            h += cyl(cx + dx, cy + dy, Z_HU - BOSS_H, BOSS_D, BOSS_H)
            h += cyl(cx + dx, cy + dy, Z_HU - BOSS_H - PEG_H, PEG_D, PEG_H)

    # screw pipes: M3x20 from the top, head sunk 4 mm, ~7 mm into the shell's columns.
    # 9 mm around the head recess (>= 1.1 mm walls), 6 mm lower down so the pipe stays clear of the
    # ESP. A one-layer skin over the recess gives the head a flat seat and prints as a plain bridge
    # with the hood face-down; push the screw through it on assembly (review 2026-12-09).
    outer = box(0, 0, Z_W, W, HOOD_L, Z_HT - Z_W)
    z_wide = Z_HT - 4.0 - 2.0
    for x, y in HOOD_COLS:
        h += cyl(x, y, Z_W, 6.0, z_wide - Z_W + 0.01) & outer
        h += cyl(x, y, z_wide, 9.0, Z_HT - z_wide) & outer
        h -= cyl(x, y, Z_W - 1, M3_CLEAR, Z_HT - 4.0 - SKIN - Z_W + 1)
        h -= cyl(x, y, Z_HT - 4.0, M3_HEAD, 5)

    # fingers that hold the board down (0.2 mm above it)
    for x, y in HOOD_FINGERS:
        h += Pos(x, y, Z_BT + 0.2) * Box(FINGER, FINGER, Z_HU - Z_BT - 0.2, align=CC)

    # top half of the USB-C opening, and a tongue that holds the probe cable in its notch
    h -= usbc_cut(Z_W - 1, USBC_Z + USBC_HOLE[1] / 2 + USBC_UP)
    h += box(W - WALL, PROBE_Y - (PROBE_SLOT - 0.4) / 2, Z_W - 0.8, WALL, PROBE_SLOT - 0.4, 0.81)
    return h


def top_plate():
    p = box(0, HOOD_L, Z_W, W, L - HOOD_L, TOP_T)
    p = round_corners(p, [(0, L), (W, L)])
    p -= cyl(*KNOB, Z_W - 1, KNOB_HOLE, TOP_T + 2)
    p -= cyl(*BUTTON, Z_W - 1, BUTTON_HOLE, TOP_T + 2)
    for x, y in PLATE_COLS:
        p -= cyl(x, y, Z_W - 1, M3_CLEAR, TOP_T + 2)
    for x, y in PLATE_FINGERS:
        p += Pos(x, y, Z_BT + 0.2) * Box(FINGER, FINGER, Z_W - Z_BT - 0.2 + 0.01, align=CC)
    return p


def face_down(part, z_top):
    """Flip a top part so its outer face lies on the bed."""
    return Pos(0, 0, z_top) * Rot(180, 0, 0) * part


if __name__ == "__main__":
    out = Path(__file__).parent / "out"
    out.mkdir(exist_ok=True)
    parts = {
        "shell": as_built(shell()),
        "top-hood": face_down(as_built(top_hood()), Z_HT),
        "top-plate": face_down(as_built(top_plate()), Z_LT),
    }
    for name, part in parts.items():
        export_stl(part, str(out / f"{name}.stl"))
        export_step(part, str(out / f"{name}.step"))
        bb = part.bounding_box()
        print(f"{name}: {bb.size.X:.1f} x {bb.size.Y:.1f} x {bb.size.Z:.1f} mm, valid={part.is_valid}")
    print(f"board top Z={Z_BT:.1f}, plate top {Z_LT:.1f}, hood top {Z_HT:.1f} (+16.8 tray = box {Z_HT + 16.8:.1f} tall)")
    print(f"button pokes {Z_BT + BUTTON_H - Z_LT:.1f} mm, knob {Z_BT + KNOB_H - Z_LT:.1f} mm above the plate")
    print(f"board gap to columns: {BX0 - 6.6:.2f} mm each side; USB-C hole Z {USBC_Z - USBC_HOLE[1]/2:.1f}-{USBC_Z + USBC_HOLE[1]/2:.1f}")
