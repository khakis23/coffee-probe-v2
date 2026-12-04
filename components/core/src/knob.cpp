#include "core/knob.hpp"

#include <algorithm>

namespace core {

uint16_t KnobFilter::update(uint16_t raw_counts) {
    const int32_t raw = std::min<int32_t>(raw_counts, kAdcFullScale);
    const int32_t target = (raw * kKnobMax * 16 + kAdcFullScale / 2) / kAdcFullScale;
    if (!primed_) {
        acc_ = target;
        primed_ = true;
    } else {
        acc_ += (target - acc_) / 4;
    }
    return static_cast<uint16_t>(std::clamp<int32_t>((acc_ + 8) / 16, 0, kKnobMax));
}

uint8_t knob_zone(uint16_t position, uint8_t zones, uint8_t current) {
    if (zones <= 1) {
        return 0;
    }
    constexpr int32_t kSpan = kKnobMax + 1;
    const int32_t pos = std::min<int32_t>(position, kKnobMax);
    const auto plain = static_cast<uint8_t>(std::min<int32_t>(pos * zones / kSpan, zones - 1));
    if (current >= zones || plain == current) {
        return plain;
    }
    // Zone c holds the positions with pos * zones / span == c: from ceil(c * span / zones) up
    // to, not including, ceil((c + 1) * span / zones).
    const int32_t low = (current * kSpan + zones - 1) / zones;
    const int32_t high = ((current + 1) * kSpan + zones - 1) / zones;
    const int32_t margin = std::min<int32_t>(kZoneHysteresis, (kSpan / zones) / 4);
    if (pos >= low - margin && pos < high + margin) {
        return current;
    }
    return plain;
}

bool KnobMotion::update(uint16_t position) {
    if (!primed_) {
        primed_ = true;
        reference_ = position;
        return false;
    }
    const int distance = position > reference_ ? position - reference_ : reference_ - position;
    if (distance < kKnobPickup) {
        return false;
    }
    reference_ = position;
    return true;
}

}  // namespace core
