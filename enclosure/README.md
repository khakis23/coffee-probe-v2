# Enclosure

The printed box for the probe (D-017). Tyler's printer is a LulzBot Mini 1 (2.85 mm filament only);
the shared toolkit is `~/.local/share/print3d/README.md` (`cadpy`, `print3d preview/slice/check`).

| File | What |
|---|---|
| `layout-ideas.html` | The agreed layout, drawings to scale, open questions (section 10) |
| `battery_tray.py` | Bottom layer: battery bay with the plug lock and latch, plus a quick outline gauge. Measurements and guesses are the constants at the top |
| `fit_card.py` | About 40 min test card: screen rim, pegs and window; 3 knob holes; 3 button holes; 3 probe-cable notches |
| `shell_and_top.py` | Middle shell (breadboard), top hood (screen; ESP and thermocouple board under it), top plate (knob, button) |
| `assembly_view.py` | Writes `out/assembly-viewer.html`: the whole box in 3D in a browser, with stand-ins for the parts |
| `out/*.stl`, `*.step`, `*.png` | Exported parts and previews. Regenerate: `cd enclosure && cadpy battery_tray.py && cadpy shell_and_top.py && cadpy assembly_view.py` |
| `out/assembly*.jpg` | Pictures of the assembled and pulled-apart box |
| `out/*.gcode` | Not in git. `cd enclosure/out && print3d slice <part>.stl -m pla --layer 0.35 --perimeters 2 --infill 15` |

Model axes are the lid view (X left to right, Y back to front), which is a mirror image of real space:
`battery_tray.as_built()` flips X on every export. Use it for any new part.

Status (2026-12-09): all parts modelled, sliced at draft settings (0.35 mm layers, 2 walls, 15 % infill,
PLA) and passed `print3d check`. **Nothing printed yet.** Order and times (estimates):

| Part | Time | PLA |
|---|---|---|
| battery-gauge | 19 min | 3 g |
| fit-card | 42 min | 9 g |
| battery-tray | 1 h 43 min | 28 g |
| shell | 2 h 11 min | 34 g |
| top-hood | 1 h 17 min | 18 g |
| top-plate | 43 min | 10 g |

Box: about 98 x 67 x 50 mm. Hardware: 8 x M3x20 and 4 x M3x10 socket-head screws, a short USB-A to USB-C cable, a dab of glue for
the screen pegs, a small cable tie (about 2.5 mm wide) pulled tight around the probe cable's outer jacket just inside the
right wall, leaving 2-3 cm of slack to the screw terminal. Its head can't pass through the slot, so a tug stops at the
wall. Check it: with the hood on, pull the cable firmly; it must not slide and the terminal wires must stay slack.

Assembly notes: the 8 screw recesses (4 under the tray, 4 on top of the hood) are covered by a thin printed skin, so
they print cleanly. Push each screw through its skin with a firm twist the first time.
