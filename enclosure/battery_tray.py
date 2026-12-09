"""CoffeeProbe enclosure, part 1: the battery tray (bottom layer).

Layout and reasoning: enclosure/layout-ideas.html (sections 1, 5, 6).

Axes (as in the layout page): X across the box, 0 = left outer face (battery slot side);
Y along the box, 0 = back outer face (USB end); Z up, 0 = bed. Printed as modelled: floor down.

The pack slides in through the open left side and stops against the right wall. A USB-A plug
pushed in from the back sits in a notch in the back wall, so the pack can't slide back out
sideways. The front wall (with crush ribs) keeps the pack pressed onto the plug. A springy beam
at the front-left corner clicks over the pack's left edge, so it stays in even unplugged.

Run:  cadpy battery_tray.py   ->  out/battery-tray.{stl,step}, out/battery-gauge.{stl,step}
"""

from pathlib import Path

from build123d import (
    Align,
    Axis,
    Box,
    Location,
    Part,
    Polyline,
    Pos,
    Cylinder,
    export_step,
    export_stl,
    extrude,
    fillet,
    make_face,
    mirror,
    Plane,
)

IN = 25.4
MIN3 = (Align.MIN, Align.MIN, Align.MIN)

# --- Measurements: Tyler, 2026-12-09, ruler (good to about +-1 mm) -------------------------
PACK_W = (2 + 7 / 16) * IN  # 61.9  width, left to right with the USB end at the back
PACK_T = (9 / 16) * IN  # 14.3  thickness
PACK_L = (3 + 3 / 16) * IN  # 81.0  length, USB end to far end
# USB-A port, seen from above with the USB end at the back (Tyler's lid-view sketch):
USBA_FROM_LEFT = 0.97 * IN  # 24.6  "just barely under 1 inch" from the pack's left side
USBA_FROM_RIGHT = (7 / 8) * IN  # 22.2  from the pack's right side

# --- Guesses: replace when measured ---------------------------------------------------------
PLUG_BODY_W = 17.0  # GUESS: width of the USB-A cable plug's plastic body (typical 15-19 mm)

# --- Design choices -------------------------------------------------------------------------
WALL = 2.0  # side walls
FLOOR = 2.0
FIT_W = 0.6  # pack width clearance (total); sideways snugness comes from the plug and latch
FIT_L = 0.6  # pack length clearance (total); ribs take most of it (snug front-to-back matters)
FIT_T = 0.5  # pack thickness clearance under the middle shell's floor
RIB = 0.4  # crush ribs on the front wall: net front-to-back play = FIT_L - RIB = 0.2 mm
NOTCH_PLAY = 2.5  # per side: a plug up to 19 mm and a port 1 mm off still clear (22 mm notch); narrow once measured
BACK = 8.0  # back wall block: screws (>= 1 mm wall outside the counterbore) and the plug notch
FRONT = 8.4  # front wall block: screws (>= 1 mm wall outside the counterbore) and the latch beam
CORNER_R = 3.0  # rounded vertical outer corners

# Latch: a beam cut free from the front block, flexing in Y (strong in-plane direction).
LATCH_L = 20.0  # beam length along X; strain at 1 mm deflection ~0.56 %, fine for PLA/PETG
LATCH_T = 1.5  # beam thickness in Y
LATCH_SLOT = 1.0  # gap behind the beam (how far it can bend)
LATCH_BUMP = 1.0  # how far the bump reaches into the bay

# Screws: M3 from underneath into the middle shell. Clearance hole + counterbore for the head.
M3_CLEAR = 3.4
M3_HEAD = 6.0
SKIN = 0.4  # thicker than one 0.35 mm layer, so the slicer always keeps it
M3_HEAD_DEPTH = 3.5  # head sunk this deep; screw length ~ (H - this) + 6..8 mm in the shell = M3x20

# --- Derived --------------------------------------------------------------------------------
W = PACK_W + FIT_W + 2 * WALL  # 66.5
BAY_W = PACK_W + FIT_W
BAY_L = PACK_L + FIT_L
L = BACK + BAY_L + FRONT  # 96.0
H = FLOOR + PACK_T + FIT_T  # 16.8
BAY_Y0, BAY_Y1 = BACK, BACK + BAY_L
PACK_X0 = W - WALL - PACK_W  # pack pushed against the right wall
USBA_X = PACK_X0 + USBA_FROM_LEFT + (PACK_W - USBA_FROM_LEFT - USBA_FROM_RIGHT) / 2
NOTCH_W = PLUG_BODY_W + 2 * NOTCH_PLAY
SCREWS = [(5.0, BACK / 2), (W - 5.0, BACK / 2), (LATCH_L + 6.0, L - FRONT / 2), (W - 5.0, L - FRONT / 2)]


def as_built(part: Part, width: float = W) -> Part:
    """The model's axes (X = left to right, Y = back to front, seen from above with the USB end at
    the top) are a mirror image of a real right-handed space. Flip X on export so the printed part
    matches the lid view: battery slot on the left, probe on the right, USB-A notch over the port."""
    return Pos(width, 0, 0) * mirror(part, about=Plane.YZ)


def box(x0, y0, z0, dx, dy, dz) -> Part:
    return Pos(x0, y0, z0) * Box(dx, dy, dz, align=MIN3)


def tray(height: float = H) -> Part:
    body = box(0, 0, 0, W, L, height)
    body = fillet(body.edges().filter_by(Axis.Z), CORNER_R)

    # The bay, open through the left side (that's the slot the pack slides in through).
    body -= box(-1, BAY_Y0, FLOOR, W - WALL + 1, BAY_L, height)

    # Notch for the USB-A plug body, open at the top (the middle shell's floor closes it).
    body -= box(USBA_X - NOTCH_W / 2, -1, FLOOR, NOTCH_W, BACK + 1.1, height)

    # Push-out opening in the right wall: push the pack out with a finger.
    body -= box(W - WALL - 0.1, BAY_Y0 + BAY_L / 2 - 11, FLOOR + 2, WALL + 1, 22, height)

    # Crush ribs on the front wall, right of the latch.
    for x in (W * 0.55, W - WALL - 8):
        body += box(x - 0.6, BAY_Y1 - RIB, FLOOR, 1.2, RIB + 0.01, height - FLOOR)

    # Latch beam: free it with a slot behind it (full height, through the floor) and a slot
    # in the floor in front of it, so only its right end stays attached.
    beam_y0 = BAY_Y1
    body -= box(-1, beam_y0 + LATCH_T, -1, LATCH_L + 1, LATCH_SLOT, height + 2)
    body -= box(-1, beam_y0 - 0.6, -1, LATCH_L + 1, 0.6 + 0.01, FLOOR + 1)
    # Bump on the beam's bay side: shallow ramp facing the opening, steeper face behind it.
    # It must sit wholly left of the pack's left face (PACK_X0), so the beam springs fully back
    # and its back slope nudges the pack against the right wall.
    bump = Polyline(
        (0.0, beam_y0 + 0.01),
        (1.4, beam_y0 - LATCH_BUMP),
        (1.9, beam_y0 - LATCH_BUMP),
        (PACK_X0 - 0.1, beam_y0 + 0.01),
        close=True,
    )
    z0 = FLOOR + 0.5  # gap under the bump so it doesn't fuse to the floor
    bump_solid = Pos(0, 0, z0) * extrude(make_face(bump), amount=height - z0 - 1.0)
    # 45-degree underside, so the bump grows out of the beam instead of starting as a ledge
    under = Polyline(
        (beam_y0 + 0.01, z0 - 0.01),
        (beam_y0 - 3.0, z0 - 0.01),
        (beam_y0 - 3.0, z0 + 3.0),
        close=True,
    )
    bump_solid -= Pos(-1, 0, 0) * extrude(Plane.YZ * make_face(under), amount=PACK_X0 + 2)
    body += bump_solid

    # Screw holes and counterbores from underneath.
    for x, y in SCREWS:
        # One-layer skin over the head recess: it prints as a plain bridge (a flat seat for the screw
        # head) instead of a ring overhang. Push the screw through it on assembly (review 2026-12-09).
        z_hole = M3_HEAD_DEPTH + SKIN
        body -= Pos(x, y, z_hole) * Cylinder(M3_CLEAR / 2, height, align=(Align.CENTER, Align.CENTER, Align.MIN))
        body -= Pos(x, y, -1) * Cylinder(M3_HEAD / 2, M3_HEAD_DEPTH + 1, align=(Align.CENTER, Align.CENTER, Align.MIN))

    return body


def outline_gauge() -> Part:
    """Quick check before the tray: a thin frame the exact size of the bay (ribs included),
    with the plug notch in its back edge. The pack should drop in with the ribs just touching,
    and the USB-A port should sit in the middle of the notch."""
    t, h = 1.6, 4.0
    g = box(-t, -t, 0, BAY_W + 2 * t, BAY_L + 2 * t, h) - box(0, 0, -1, BAY_W, BAY_L, h + 2)
    for x in (W * 0.55 - WALL, BAY_W - 8):
        g += box(x - 0.6, BAY_L - RIB, 0, 1.2, RIB + 0.01, h)
    g -= box(USBA_X - WALL - NOTCH_W / 2, -t - 1, 1.5, NOTCH_W, t + 1.1, h)
    return Pos(t, t, 0) * g


def thickness_fork() -> Part:
    """Slides over the pack's thickness: it should slip on with a light drag."""
    gap = PACK_T + FIT_T
    fork = box(0, 0, 0, 24, gap + 8, 3) - box(6, 4, -1, 20, gap, 5)
    return fork


if __name__ == "__main__":
    out = Path(__file__).parent / "out"
    out.mkdir(exist_ok=True)

    full = as_built(tray())
    export_stl(full, str(out / "battery-tray.stl"))
    export_step(full, str(out / "battery-tray.step"))

    gauge = as_built(outline_gauge(), BAY_W + 3.2) + Pos(BAY_W + 10, 10, 0) * thickness_fork()
    export_stl(gauge, str(out / "battery-gauge.stl"))
    export_step(gauge, str(out / "battery-gauge.step"))

    bb = full.bounding_box()
    print(f"tray {bb.size.X:.1f} x {bb.size.Y:.1f} x {bb.size.Z:.1f} mm, volume {full.volume / 1000:.1f} cm3")
    print(f"pack left face at X={PACK_X0:.2f}, USB-A centre X={USBA_X:.2f}, notch {NOTCH_W:.1f} wide")
    print(f"bay {BAY_W:.1f} x {BAY_L:.1f} x {PACK_T + FIT_T:.1f}")
