#include <doctest/doctest.h>

#include "core/knob.hpp"

using core::kKnobMax;
using core::kNoZone;
using core::knob_zone;
using core::KnobFilter;
using core::KnobMotion;

// Expected values are worked by hand in the comments.

TEST_CASE("knob filter: first sample is taken as is, full scale is 1000, middle is 500") {
    KnobFilter f;
    CHECK(f.update(4095) == 1000);  // target 16000 (x16) -> 1000
    KnobFilter g;
    CHECK(g.update(0) == 0);
    KnobFilter h;
    CHECK(h.update(2048) == 500);  // (2048 * 16000 + 2047) / 4095 = 8002 -> (8002 + 8) / 16 = 500
    KnobFilter big;
    CHECK(big.update(65535) == 1000);  // Clamped to full scale.
}

TEST_CASE("knob filter: a step is smoothed, then settles exactly") {
    KnobFilter f;
    f.update(0);
    CHECK(f.update(4095) == 250);  // acc 0 + 16000 / 4 = 4000 -> 250
    CHECK(f.update(4095) == 438);  // 4000 + 12000 / 4 = 7000 -> (7000 + 8) / 16 = 438
    uint16_t last = 0;
    for (int i = 0; i < 40; ++i) {
        last = f.update(4095);
    }
    CHECK(last == 1000);  // The remainder below 4/16 rounds away.
    for (int i = 0; i < 40; ++i) {
        last = f.update(0);
    }
    CHECK(last == 0);
}

TEST_CASE("knob zone: equal slices, ends map to the first and last") {
    CHECK(knob_zone(0, 11, kNoZone) == 0);
    CHECK(knob_zone(1000, 11, kNoZone) == 10);
    CHECK(knob_zone(501, 2, kNoZone) == 1);  // Zone 1 starts at ceil(1001 / 2) = 501.
    CHECK(knob_zone(500, 2, kNoZone) == 0);
    CHECK(knob_zone(1000, 41, kNoZone) == 40);
    CHECK(knob_zone(5000, 4, kNoZone) == 3);  // Out of range clamps.
    CHECK(knob_zone(700, 0, kNoZone) == 0);
    CHECK(knob_zone(700, 1, kNoZone) == 0);
}

TEST_CASE("knob zone: hysteresis keeps the current zone near its edges") {
    // Two zones: 0 = [0, 501), 1 = [501, 1001), margin min(12, 500 / 4) = 12.
    CHECK(knob_zone(505, 2, 0) == 0);
    CHECK(knob_zone(512, 2, 0) == 0);
    CHECK(knob_zone(513, 2, 0) == 1);
    CHECK(knob_zone(495, 2, 1) == 1);
    CHECK(knob_zone(489, 2, 1) == 1);
    CHECK(knob_zone(488, 2, 1) == 0);
    // 41 zones are 24 wide (1001 / 41), margin min(12, 24 / 4) = 6.
    // Zone 20 = [ceil(20 * 1001 / 41), ceil(21 * 1001 / 41)) = [489, 513).
    CHECK(knob_zone(518, 41, 20) == 20);
    CHECK(knob_zone(519, 41, 20) == 21);  // 519 * 41 / 1001 = 21.3
    CHECK(knob_zone(483, 41, 20) == 20);
    CHECK(knob_zone(482, 41, 20) == 19);  // 482 * 41 / 1001 = 19.7
    // A far jump ignores the current zone.
    CHECK(knob_zone(1000, 41, 20) == 40);
    // A current zone out of range is treated as none.
    CHECK(knob_zone(505, 2, 7) == 1);  // 505 * 2 / 1001 = 1
}

TEST_CASE("knob motion: reports a deliberate turn, not jitter") {
    KnobMotion m;
    CHECK_FALSE(m.update(500));  // First sample: the reference.
    CHECK_FALSE(m.update(539));
    CHECK_FALSE(m.update(461));
    CHECK(m.update(540));
    CHECK_FALSE(m.update(579));  // Reference is now 540.
    CHECK(m.update(500));
    CHECK(m.update(0));
}
