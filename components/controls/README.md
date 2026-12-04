# controls

The probe's one push button and its knob (a potentiometer on an ADC1 pin, D-014). Turns the
button's noisy level into short/long presses through `core::Debouncer` and the knob's ADC samples
into a smoothed position (0..1000) through `core::KnobFilter`. The menu that uses them is
`core::menu` (host-tested). See [docs/architecture.md](../../docs/architecture.md) → *Code layout*.

- API: `init()`, `poll(now_ms)` (every 10 ms from the UI task, the only caller; returns at most one
  press and the knob position), `button_down()` (debounced, for idle dimming), `button_raw_down()`
  (raw level for the power-on factory reset in `app_main`).
- A button already down when polling starts is ignored until released (still held after the
  power-on factory reset, it must not open the menu).
- A short press is released within 0.6 s; a long press fires once at 0.8 s (`core/button.hpp`).
  A long press opens the menu, so a stray tap during a roast never hides the temperature.
- The knob uses the `adc_oneshot` driver at 12 dB attenuation. If its setup or a read fails, the
  knob reads as absent (the menu then can't change values, but the button and the temperature
  keep working) and the failure is logged at most every 10 s.
- Pins come from `board/board.hpp`, never from literals here.
