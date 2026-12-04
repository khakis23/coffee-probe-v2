#pragma once

#include <cstdint>

// The settings knob: a plain potentiometer read by the ADC (D-014). Pure logic, host-tested:
// the controls driver feeds raw samples in, the menu reads positions out.
namespace core {

// Knob position after filtering: 0 = fully counter-clockwise, kKnobMax = fully clockwise.
inline constexpr uint16_t kKnobMax = 1000;
// The C3's ADC is 12-bit. With 12 dB attenuation it saturates a little below 3.3 V, so the last
// part of the knob's travel reads as kKnobMax. That only widens the last zone slightly.
inline constexpr uint16_t kAdcFullScale = 4095;
// How far the knob must turn (out of kKnobMax, about 11 degrees of a 270-degree knob) before it
// takes over a page, or counts as someone at the probe. Larger than the filtered noise, so a
// knob nobody touches never changes anything.
inline constexpr uint16_t kKnobPickup = 40;
// How far past a zone's edge the knob must go before the zone changes, so a knob resting on an
// edge doesn't flicker between two choices. Capped at a quarter of the zone width.
inline constexpr uint16_t kZoneHysteresis = 12;
// Returned as `current` by callers that have no zone yet.
inline constexpr uint8_t kNoZone = 0xFF;

// Smooths raw ADC samples (one per 10 ms poll) into a position 0..kKnobMax. Exponential average
// with weight 1/4, so a turn settles within about 50 ms and single-sample noise is quartered.
class KnobFilter {
   public:
    uint16_t update(uint16_t raw_counts);

   private:
    bool primed_{false};
    int32_t acc_{0};  // Position x 16, for sub-step precision.
};

// Which of `zones` equal slices of the travel the position falls in (0 = counter-clockwise end).
// Stays at `current` while the position is within the hysteresis of current's edges; a
// `current` of kNoZone (or out of range) gives the plain zone. zones of 0 or 1 gives 0.
uint8_t knob_zone(uint16_t position, uint8_t zones, uint8_t current);

// Reports a deliberate turn: true when the position has moved kKnobPickup or more since the last
// time it reported one (or since the first sample). For the screen's idle dimming.
class KnobMotion {
   public:
    bool update(uint16_t position);

   private:
    bool primed_{false};
    uint16_t reference_{0};
};

}  // namespace core
