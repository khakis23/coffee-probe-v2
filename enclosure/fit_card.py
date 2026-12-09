"""CoffeeProbe enclosure: fit card (a small flat test print, before the lid).

One plate, the same thickness as the lid, that checks the lid's fit-critical spots on the real parts:
  - the screen: board drops between the rim and onto 4 pegs, glass against the plate, picture in the window
  - the knob and the button: a row of holes each, try the part in each and keep the snug one
  - the probe cable: 3 notches on the top edge, keep the one that grips without squashing

Printed face down: Z=0 is the lid's outer face. Rim, pegs and the size labels are on the inside face.

Run:  cadpy fit_card.py   ->  out/fit-card.{stl,step}
"""

from pathlib import Path

from build123d import (
    Align,
    Box,
    Cylinder,
    FontStyle,
    Pos,
    Text,
    chamfer,
    export_step,
    export_stl,
    extrude,
)

IN = 25.4

# --- Measurements: Tyler, 2026-12-09, ruler (good to about +-1 mm) -------------------------
SCREEN_BOARD = (1 + 1 / 8) * IN  # 28.6  square board
SCREEN_HOLES = (15 / 16) * IN  # 23.8  hole centre to centre, assumed the same across and down
SCREEN_VIEW = (1.0 * IN, 0.5 * IN)  # 25.4 x 12.7 "screen itself, about"
PROBE_CABLE = 3.0  # "slightly less than 1/8 in"
KNOB_WIDEST = (3 / 16) * IN  # 4.8  "3/16ths is all"; knob 7/8 in tall from the board, soldered to it

# --- Guesses (this card exists to check them) ---------------------------------------------
WINDOW = (23.0, 12.0)  # lit area of a 0.96" 128x64 is about 21.7 x 10.9; centred on the board (guess)
PEG_D = 1.8  # screen holes are usually 2.0-2.2 mm (M2)
KNOB_HOLES = [5.5, 7.5, 10.4]  # knob is 3/16 in (4.8) wide; 10.4 is the lid's hole (room for the 0.1 in grid)
BUTTON_HOLES = [13.5, 16.5, 18.3]  # cap is 1/2 in (12.7); 18.3 is the lid's hole (room for the 0.1 in grid)
CABLE_NOTCHES = [3.0, 3.4, 3.8]

# --- Design --------------------------------------------------------------------------------
LID_T = 1.6  # thinner than the 2.5 mm lid, to print fast; the holes test the same
SCREEN_T = 2.5  # but the screen section is lid-thick, so the window reads like the real hood's
RIM_GAP = 0.6  # board outline clearance (total)
RIM_W = 1.2
RIM_H = 2.5
BOSS_D, BOSS_H = 4.5, 1.2  # board rests here only if the glass is thinner than this
PEG_H = 3.0
WIN_CHAMFER = 1.0  # same bevel as the hood's window
LABEL_H, LABEL_T = 3.5, 0.6

W, H = 104.0, 50.0
SCR_C = (20.0, 26.0)  # screen centre on the card
NOTCH_DEPTH = 6.0


def label(txt: str, x: float, y: float):
    t = Text(txt, font_size=LABEL_H, font_style=FontStyle.BOLD, align=(Align.CENTER, Align.CENTER))
    return Pos(x, y, LID_T) * extrude(t, LABEL_T)


def fit_card():
    plate = Box(W, H, LID_T, align=(Align.MIN, Align.MIN, Align.MIN))
    cx, cy = SCR_C
    inner = SCREEN_BOARD + RIM_GAP
    outer = inner + 2 * RIM_W
    plate += Pos(cx, cy, 0) * Box(outer, outer, SCREEN_T, align=(Align.CENTER, Align.CENTER, Align.MIN))

    # screen window, bevelled on the outer face (Z=0)
    win = Pos(cx, cy, -0.5) * Box(*WINDOW, SCREEN_T + 1, align=(Align.CENTER, Align.CENTER, Align.MIN))
    plate -= win
    bottom_edges = plate.edges().filter_by(
        lambda e: abs(e.center().Z) < 0.01
        and abs(e.center().X - cx) < WINDOW[0] / 2 + 0.01
        and abs(e.center().Y - cy) < WINDOW[1] / 2 + 0.01
    )
    plate = chamfer(bottom_edges, WIN_CHAMFER)

    # rim around the board, on the inside face
    rim = Pos(cx, cy, SCREEN_T) * Box(outer, outer, RIM_H, align=(Align.CENTER, Align.CENTER, Align.MIN))
    rim -= Pos(cx, cy, SCREEN_T) * Box(inner, inner, RIM_H, align=(Align.CENTER, Align.CENTER, Align.MIN))
    plate += rim

    # bosses + pegs through the board's 4 holes
    h = SCREEN_HOLES / 2
    for dx in (-h, h):
        for dy in (-h, h):
            plate += Pos(cx + dx, cy + dy, SCREEN_T) * Cylinder(BOSS_D / 2, BOSS_H, align=(Align.CENTER, Align.CENTER, Align.MIN))
            plate += Pos(cx + dx, cy + dy, SCREEN_T + BOSS_H) * Cylinder(PEG_D / 2, PEG_H, align=(Align.CENTER, Align.CENTER, Align.MIN))

    # knob holes (row A) and button holes (row B), labelled in mm
    for i, d in enumerate(KNOB_HOLES):
        x = 50 + i * 19
        plate -= Pos(x, 10, 0) * Cylinder(d / 2, LID_T, align=(Align.CENTER, Align.CENTER, Align.MIN))
        plate += label(f"{d:g}", x, 19.5)
    for i, d in enumerate(BUTTON_HOLES):
        x = 49 + i * 20 + (3 if d > 15 else 0)
        plate -= Pos(x, 34, 0) * Cylinder(d / 2, LID_T, align=(Align.CENTER, Align.CENTER, Align.MIN))
        plate += label(f"{d:g}", x, 46)

    # probe-cable notches on the top edge (Y=0) of the screen section, U-shaped
    for i, d in enumerate(CABLE_NOTCHES):
        x = 8 + i * 12
        plate -= Pos(x, 0, 0) * Box(d, NOTCH_DEPTH - d / 2, LID_T, align=(Align.CENTER, Align.MIN, Align.MIN))
        plate -= Pos(x, NOTCH_DEPTH - d / 2, 0) * Cylinder(d / 2, LID_T, align=(Align.CENTER, Align.CENTER, Align.MIN))
    return plate


if __name__ == "__main__":
    out = Path(__file__).parent / "out"
    out.mkdir(exist_ok=True)
    card = fit_card()
    export_stl(card, str(out / "fit-card.stl"))
    export_step(card, str(out / "fit-card.step"))
    bb = card.bounding_box()
    print(f"fit card {bb.size.X:.1f} x {bb.size.Y:.1f} x {bb.size.Z:.1f} mm, valid={card.is_valid}")
