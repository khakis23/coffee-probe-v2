#pragma once

#include <cstdint>

#include "core/framebuffer.hpp"
#include "esp_err.h"

namespace display {

// The UI task owns the bus and calls this API. Initialization may be retried after failure.
esp_err_t init();

// Brightness 0..3 and a 180-degree flip (settings). Call before init() or any time after;
// a change is sent with the next show().
void configure(uint8_t brightness, bool flip);

// Sends changed pages within the flush budget. now_ms is the monotonic uptime in milliseconds.
// Returns true only when the whole frame is on the panel (every page current, panel on).
bool show(const core::Framebuffer& frame, uint32_t now_ms);

// Makes the next show() set the panel up again, redraw every page and switch it on, as the
// periodic refresh does (no blank in between). For screens that must be known to be visible,
// e.g. before a tap may confirm a factory reset: a panel that reset itself to blank without
// an I2C error would otherwise only get the changed pages (Codex review).
void refresh();

// Whether the last transfer succeeded.
bool ok();

}  // namespace display
