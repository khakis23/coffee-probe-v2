#pragma once

#include <cstdint>
#include <optional>

#include "core/button.hpp"
#include "esp_err.h"

// The probe's controls (D-014): one push button and a knob (a potentiometer on an ADC1 pin).
namespace controls {

// Configures the button pin (input, pull-up, active low) and the knob's ADC channel. Safe to
// call again; a part that is already set up is left alone. Returns the first error, but sets up
// whatever it can: a failed knob still leaves the button working.
esp_err_t init();

struct Input {
    std::optional<core::ButtonEvent> press;  // A short or long press that just completed.
    std::optional<uint16_t> knob;            // Filtered 0..core::kKnobMax; none if unreadable.
};

// Call every 10 ms from the UI task (the only caller): debounces the button and reads the knob.
Input poll(uint32_t now_ms);

// Whether the button is down (debounced), for the screen's idle dimming: a press held between a
// short and a long press produces no event but is still someone at the probe.
bool button_down();

// The button's raw level, for the power-on factory reset before the UI task starts.
bool button_raw_down();

}  // namespace controls
