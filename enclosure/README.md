# Enclosure

The printed box for the probe (D-017). Tyler's printer is a LulzBot Mini 1 (2.85 mm filament only);
the shared toolkit is `~/.local/share/print3d/README.md` (`cadpy`, `print3d preview/slice/check`).

| File | What |
|---|---|
| `layout-ideas.html` | The agreed layout, drawings to scale, open questions (section 10) |
| `battery_tray.py` | Bottom layer: battery bay with the plug lock and latch, plus a quick outline gauge. Measurements and guesses are the constants at the top |
| `fit_card.py` | About 40 min test card: screen rim, pegs and window; 3 knob holes; 3 button holes; 3 probe-cable notches |
| `out/*.stl`, `*.step`, `*.png` | Exported parts and previews. Regenerate: `cd enclosure && cadpy battery_tray.py` |
| `out/*.gcode` | Not in git. `cd enclosure/out && print3d slice <part>.stl -m pla` (or `-m petg`) |

Status (2026-12-09): only the battery tray exists, sliced for PLA and checked by `print3d check`,
**not yet printed**. Print order: `battery-gauge` first (about 23 min, 3 g PLA), then `battery-tray`
(about 2 h 20 min, 29 g PLA). Fit card (about 40 min at draft settings: `print3d slice fit-card.stl -m pla --layer 0.35 --perimeters 2`) before the lid.
A draft tray: `--layer 0.35 --infill 10 --perimeters 2`, about 1 h 42 min. Middle shell and lid come after the fit card.
