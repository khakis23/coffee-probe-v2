#include <doctest/doctest.h>

#include <string>

#include "core/menu.hpp"
#include "core/ui.hpp"

using core::ButtonEvent;
using core::Framebuffer;
using core::kKnobMax;
using core::Settings;
using core::TcChip;
namespace menu = core::menu;
namespace ui = core::ui;
using menu::Action;
using menu::Item;
using menu::Menu;
using menu::Mode;

namespace {

constexpr ButtonEvent kTap = ButtonEvent::Short;
constexpr ButtonEvent kHold = ButtonEvent::Long;
// Knob readings in the tests come this long after the page opened, past the settling time.
constexpr uint32_t kT = menu::kKnobSettleMs;

// The middle of zone `zone` of `zones` on the knob's 0..1000 travel.
uint16_t centre(int zone, int zones) {
    return static_cast<uint16_t>((2 * zone + 1) * (kKnobMax + 1) / (2 * zones));
}

// Feeds enough readings at `position` for a freshly opened page to finish settling.
void settle(Menu& m, uint16_t position, uint32_t now = kT) {
    for (int i = 0; i < menu::kKnobSettleSamples; ++i) {
        m.knob(position, now);
    }
}

// Turns the knob so it points at zone `zone` of `zones`: first to the far end (well past the
// pickup distance from anywhere near the target; long enough to settle a new page), then to the
// target.
void turn_to(Menu& m, int zone, int zones, uint32_t now = 0) {
    const uint16_t target = centre(zone, zones);
    const uint16_t far_end = target < kKnobMax / 2 ? kKnobMax : 0;
    settle(m, far_end, now + kT);
    m.knob(far_end, now + kT);
    m.knob(target, now + kT);
}

// Opens the menu (knob resting in the middle) and moves the cursor to item.
void open_at(Menu& m, Item item, uint32_t now = 0) {
    m.knob(kKnobMax / 2, now);
    REQUIRE(m.handle(kHold, now) == Action::None);
    REQUIRE(m.mode() == Mode::List);
    turn_to(m, static_cast<int>(item), menu::kItemCount, now);
    REQUIRE(m.cursor() == item);
}

// Opens item's editor, the knob resting on the item's row.
void edit(Menu& m, Item item) {
    open_at(m, item);
    m.handle(kTap, 0);
    REQUIRE(m.mode() == Mode::Edit);
    settle(m, centre(static_cast<int>(item), menu::kItemCount));
}

// The list row the knob points at, at `position`.
Item row_at(uint16_t position) {
    return static_cast<Item>(position * menu::kItemCount / (kKnobMax + 1));
}

std::string text(Item item, const Settings& s) {
    char buf[12];
    return std::string(menu::value_text(item, s, buf));
}

}  // namespace

TEST_CASE("menu: only a hold opens it; the knob does nothing while closed") {
    Menu m{Settings{}};
    CHECK(m.handle(kTap, 0) == Action::None);
    CHECK(m.mode() == Mode::Closed);
    for (uint16_t p : {0, 1000, 300, 900}) {
        m.knob(p, kT);
        CHECK(m.mode() == Mode::Closed);
    }
    CHECK(m.draft() == Settings{});
    CHECK(m.handle(kHold, 0) == Action::None);
    CHECK(m.mode() == Mode::List);
    CHECK(m.cursor() == row_at(900));  // Opens where the knob was left while closed.
}

TEST_CASE("menu: the list opens where the knob points and follows it at once (#64)") {
    Menu m{Settings{}};
    m.knob(560, 0);
    m.handle(kHold, 0);
    CHECK(m.cursor() == Item::Flip);  // 560 * 11 / 1001 = 6, before any further reading.
    m.knob(560, 1);                   // Readings right after opening don't wait to settle.
    CHECK(m.cursor() == Item::Flip);
    settle(m, 560);
    m.knob(540, kT);  // Row 6 starts at 546; the 12 hysteresis margin holds it down to 534.
    CHECK(m.cursor() == Item::Flip);
    m.knob(530, kT);  // 530 * 11 / 1001 = 5.
    CHECK(m.cursor() == Item::Brightness);
    m.knob(0, kT);
    CHECK(m.cursor() == Item::TcChip);
}

TEST_CASE("menu: a list opened while the knob is still catching up ends on the row it settles on") {
    // Codex review: the filtered knob may still be moving when an editor returns to the list.
    Menu m{Settings{}};
    m.knob(805, 0);   // Row 8 (Diagnostics) ends at 819...
    m.handle(kHold, 0);
    REQUIRE(m.cursor() == Item::Diagnostics);
    m.knob(815, 20);  // ...within the hysteresis margin...
    m.knob(825, 40);  // ...and settles in row 9.
    CHECK(m.cursor() == Item::FactoryReset);
    settle(m, 825);
    m.knob(815, kT);  // Once settled, the margin holds the row again.
    CHECK(m.cursor() == Item::FactoryReset);
}

TEST_CASE("menu: knob readings missed while the list opened still get the settling time") {
    Menu m{Settings{}};
    m.knob(805, 0);
    m.handle(kHold, 0);
    REQUIRE(m.cursor() == Item::Diagnostics);
    m.knob(815, 500);  // The first reading after ADC errors, past the 200 ms...
    m.knob(825, 510);  // ...but the catch-up still moves the row.
    CHECK(m.cursor() == Item::FactoryReset);
}

TEST_CASE("menu: a turn within one row still keeps the menu open (Codex review)") {
    Menu m{Settings{}};
    m.knob(10, 0);
    m.handle(kHold, 0);
    m.knob(10 + core::kKnobPickup, menu::kIdleCloseMs - 1000);  // Still row 0.
    REQUIRE(m.cursor() == Item::TcChip);
    m.tick(menu::kIdleCloseMs);
    CHECK(m.mode() == Mode::List);
    m.knob(10 + core::kKnobPickup + 5, menu::kIdleCloseMs + 1000);  // Jitter doesn't count.
    m.tick(2 * menu::kIdleCloseMs - 1000);
    CHECK(m.mode() == Mode::Closed);
}

TEST_CASE("menu: a knob never read before leaves the list at the top until its first reading") {
    Menu m{Settings{}};
    m.handle(kHold, 0);
    CHECK(m.cursor() == Item::TcChip);
    m.knob(900, 0);
    CHECK(m.cursor() == row_at(900));
}

TEST_CASE("menu: back from an editor, the list shows the row the knob now points at") {
    Menu m{Settings{}};
    edit(m, Item::Offset);
    turn_to(m, 40, 41);  // +10.0 F: the knob at the clockwise end.
    REQUIRE(m.handle(kTap, 0) == Action::Save);
    CHECK(m.mode() == Mode::List);
    CHECK(m.cursor() == row_at(centre(40, 41)));
    CHECK(m.cursor() == Item::Exit);
}

TEST_CASE("menu: the knob's ends are the list's ends; hold or Exit closes") {
    Menu m{Settings{}};
    open_at(m, Item::Exit);
    m.knob(0, kT);
    CHECK(m.cursor() == Item::TcChip);
    m.knob(1000, kT);
    CHECK(m.cursor() == Item::Exit);
    CHECK(m.handle(kTap, 0) == Action::None);
    CHECK(m.mode() == Mode::Closed);

    open_at(m, Item::Offset);
    CHECK(m.handle(kHold, 0) == Action::None);
    CHECK(m.mode() == Mode::Closed);
}

TEST_CASE("menu: reopening starts where the knob points, with the saved values") {
    Menu m{Settings{}};
    edit(m, Item::Brightness);
    turn_to(m, 0, 4);  // Unsaved change.
    m.close();
    CHECK(m.mode() == Mode::Closed);
    CHECK(m.draft() == m.settings());
    m.handle(kHold, 0);
    CHECK(m.cursor() == row_at(centre(0, 4)));
    CHECK(m.draft() == m.settings());
}

TEST_CASE("menu: opening an editor shows the saved value until the knob turns") {
    Settings start{};
    start.brightness = 1;
    Menu m{start};
    edit(m, Item::Brightness);  // The knob points at zone 5 of 11 = 4 of 4: "High".
    CHECK(m.draft() == start);
    turn_to(m, 3, 4);
    CHECK(m.draft().brightness == 3);
    CHECK(m.settings().brightness == 1);
}

TEST_CASE("menu: hold cancels an edit") {
    Settings start{};
    Menu m{start};
    edit(m, Item::Flip);
    turn_to(m, 1, 2);
    CHECK(m.draft().display_flip);
    CHECK(m.handle(kHold, 0) == Action::None);
    CHECK(m.mode() == Mode::List);
    CHECK(m.cursor() == row_at(centre(1, 2)));  // Where the editor left the knob.
    CHECK(m.settings() == start);
    CHECK(m.draft() == start);
}

TEST_CASE("menu: a tap with nothing changed writes nothing") {
    Menu m{Settings{}};
    edit(m, Item::Channel);
    turn_to(m, 2, 3);
    turn_to(m, 1, 3);  // Back to 6.
    CHECK(m.handle(kTap, 0) == Action::None);
    CHECK(m.mode() == Mode::List);
}

TEST_CASE("menu: saving a live setting returns Save and goes back to the list") {
    Menu m{Settings{}};
    edit(m, Item::Offset);
    turn_to(m, 23, 41);  // -10.0 + 23 * 0.5 = +1.5 F
    CHECK(m.handle(kTap, 0) == Action::Save);
    CHECK(m.mode() == Mode::List);
    CHECK(m.settings().offset_deci_f == 15);
    CHECK(m.cursor() == row_at(centre(23, 41)));
}

TEST_CASE("menu: settings that need a restart ask for one") {
    for (const Item item : {Item::TcChip, Item::Grounded, Item::Channel, Item::TxPower}) {
        CAPTURE(static_cast<int>(item));
        CHECK(menu::needs_restart(item));
        auto save_change = [item](Menu& m) {
            edit(m, item);
            turn_to(m, 0, menu::choice_count(item));
            turn_to(m, menu::choice_count(item) - 1, menu::choice_count(item));
            REQUIRE(m.draft() != m.settings());
            REQUIRE(m.handle(kTap, 0) == Action::Save);
            REQUIRE(m.mode() == Mode::RestartPrompt);
        };

        SUBCASE("Later is chosen until the knob picks Restart; a tap on Later keeps it saved") {
            Menu m{Settings{}};
            save_change(m);
            CHECK_FALSE(m.action_chosen());
            const Settings saved = m.settings();
            CHECK(m.handle(kTap, 0) == Action::None);  // Review of #23: a double tap.
            CHECK(m.mode() == Mode::List);
            CHECK(m.settings() == saved);
        }
        SUBCASE("the knob on Restart and a tap restarts") {
            Menu m{Settings{}};
            save_change(m);
            turn_to(m, 1, 2);
            CHECK(m.action_chosen());
            CHECK(m.handle(kTap, 0) == Action::Restart);
            CHECK(m.mode() == Mode::Closed);
        }
        SUBCASE("a hold goes back even with Restart chosen") {
            Menu m{Settings{}};
            save_change(m);
            turn_to(m, 1, 2);
            CHECK(m.handle(kHold, 0) == Action::None);
            CHECK(m.mode() == Mode::List);
        }
    }
    for (const Item item : {Item::Offset, Item::Brightness, Item::Flip, Item::ShowPassword}) {
        CHECK_FALSE(menu::needs_restart(item));
    }
}

TEST_CASE("menu: the restart prompt ignores where the knob was left by the editor") {
    Menu m{Settings{}};
    edit(m, Item::Channel);
    turn_to(m, 2, 3);  // Knob near the clockwise end, where "Restart" sits.
    REQUIRE(m.handle(kTap, 0) == Action::Save);
    REQUIRE(m.mode() == Mode::RestartPrompt);
    CHECK_FALSE(m.action_chosen());
    m.knob(centre(2, 3) + 10, kT);  // A nudge, less than the pickup distance.
    CHECK_FALSE(m.action_chosen());
}

TEST_CASE("menu: every setting's editor") {
    Menu m{Settings{}};

    SUBCASE("probe chip") {
        edit(m, Item::TcChip);
        turn_to(m, 1, 2);
        CHECK(m.draft().tc_chip == TcChip::Max6675);
        turn_to(m, 0, 2);
        CHECK(m.draft().tc_chip == TcChip::Max31855);
    }
    SUBCASE("yes/no settings: counter-clockwise No, clockwise Yes") {
        edit(m, Item::Grounded);
        turn_to(m, 1, 2);
        CHECK(m.draft().grounded_probe);
        m.close();
        edit(m, Item::ShowPassword);
        turn_to(m, 0, 2);
        CHECK_FALSE(m.draft().show_password);
        m.close();
        edit(m, Item::Flip);
        turn_to(m, 1, 2);
        CHECK(m.draft().display_flip);
    }
    SUBCASE("offset: -10.0 to +10.0 F in 0.5 F steps") {
        edit(m, Item::Offset);
        m.knob(0, kT);
        CHECK(m.draft().offset_deci_f == -100);
        m.knob(1000, kT);
        CHECK(m.draft().offset_deci_f == 100);
        turn_to(m, 20, 41);
        CHECK(m.draft().offset_deci_f == 0);
        turn_to(m, 19, 41);
        CHECK(m.draft().offset_deci_f == -5);
    }
    SUBCASE("channel 1, 6, 11") {
        edit(m, Item::Channel);
        CHECK(m.draft().wifi_channel == 6);
        turn_to(m, 0, 3);
        CHECK(m.draft().wifi_channel == 1);
        turn_to(m, 2, 3);
        CHECK(m.draft().wifi_channel == 11);
    }
    SUBCASE("Wi-Fi power Auto, Low, Medium, High") {
        edit(m, Item::TxPower);
        CHECK(text(Item::TxPower, m.draft()) == "Auto");
        turn_to(m, 1, 4);
        CHECK(m.draft().tx_power_qdbm == 32);
        CHECK(text(Item::TxPower, m.draft()) == "Low");
        turn_to(m, 2, 4);
        CHECK(text(Item::TxPower, m.draft()) == "Medium");
        turn_to(m, 3, 4);
        CHECK(m.draft().tx_power_qdbm == 78);
        CHECK(text(Item::TxPower, m.draft()) == "High");
        turn_to(m, 0, 4);
        CHECK(m.draft().tx_power_qdbm == 0);
    }
    SUBCASE("brightness 1..4") {
        edit(m, Item::Brightness);
        CHECK(m.draft().brightness == 3);
        m.knob(0, kT);
        CHECK(m.draft().brightness == 0);
        CHECK(text(Item::Brightness, m.draft()) == "1");
    }
}

TEST_CASE("menu: choice counts and positions") {
    CHECK(menu::choice_count(Item::Offset) == 41);
    CHECK(menu::choice_count(Item::Channel) == 3);
    CHECK(menu::choice_count(Item::TxPower) == 4);
    CHECK(menu::choice_count(Item::Brightness) == 4);
    CHECK(menu::choice_count(Item::TcChip) == 2);
    CHECK(menu::choice_count(Item::Diagnostics) == 0);
    CHECK(menu::choice_count(Item::FactoryReset) == 0);
    CHECK(menu::choice_count(Item::Exit) == 0);

    Settings s{};
    CHECK(menu::choice_index(Item::Offset, s) == 20);
    s.offset_deci_f = 13;  // Nearest step +1.5 F: (13 + 100 + 2) / 5 = 23.
    CHECK(menu::choice_index(Item::Offset, s) == 23);
    s.offset_deci_f = -100;
    CHECK(menu::choice_index(Item::Offset, s) == 0);
    s.tx_power_qdbm = 34;  // Not offered; nearest is Low (32).
    CHECK(menu::choice_index(Item::TxPower, s) == 1);
    s.wifi_channel = 3;  // Nearest is 1.
    CHECK(menu::choice_index(Item::Channel, s) == 0);
    CHECK(menu::choice_index(Item::Brightness, s) == 3);
}

TEST_CASE("menu: a Wi-Fi power the menu doesn't offer shows as Custom until changed") {
    Settings s{};
    s.tx_power_qdbm = 34;
    CHECK(text(Item::TxPower, s) == "Custom");
    Menu m{s};
    edit(m, Item::TxPower);
    CHECK(m.draft().tx_power_qdbm == 34);
    turn_to(m, 0, 4);
    CHECK(m.draft().tx_power_qdbm == 0);
}

TEST_CASE("menu: diagnostics shows the page the knob points at; any press goes back") {
    Menu m{Settings{}};
    open_at(m, Item::Diagnostics);
    CHECK(m.handle(kTap, 0) == Action::None);
    CHECK(m.mode() == Mode::Diagnostics);
    // The knob is still on the Diagnostics row, in the last third of its travel.
    CHECK(m.diagnostics_page() == centre(static_cast<int>(Item::Diagnostics), menu::kItemCount) *
                                      menu::kDiagnosticsPages / (kKnobMax + 1));
    CHECK(m.diagnostics_page() == 2);
    turn_to(m, 1, 3);
    CHECK(m.diagnostics_page() == 1);
    turn_to(m, 0, 3);
    CHECK(m.diagnostics_page() == 0);
    turn_to(m, 2, 3);
    CHECK(m.diagnostics_page() == 2);
    for (const auto e : {kTap, kHold}) {
        turn_to(m, 1, 3);
        m.handle(e, 0);
        CHECK(m.mode() == Mode::List);
        CHECK(m.cursor() == row_at(centre(1, 3)));  // The list, too, is where the knob is.
        m.knob(0, kT);
        m.handle(kTap, 0);  // Row 0 opens the probe chip's editor, not diagnostics.
        CHECK(m.mode() == Mode::Edit);
        m.handle(kHold, 0);
        turn_to(m, static_cast<int>(Item::Diagnostics), menu::kItemCount);
        m.handle(kTap, 0);
        REQUIRE(m.mode() == Mode::Diagnostics);
    }
}

TEST_CASE("menu: factory reset needs the knob on Reset and a tap") {
    Menu m{Settings{}};
    open_at(m, Item::FactoryReset);
    m.handle(kTap, 0);
    CHECK(m.mode() == Mode::ConfirmReset);
    CHECK_FALSE(m.action_chosen());
    CHECK(m.handle(kTap, 0) == Action::None);  // Keep is chosen: back to the list.
    CHECK(m.mode() == Mode::List);

    m.handle(kTap, 0);
    REQUIRE(m.mode() == Mode::ConfirmReset);
    turn_to(m, 1, 2);
    CHECK(m.action_chosen());
    CHECK(m.handle(kHold, 0) == Action::None);  // A hold always goes back.
    CHECK(m.mode() == Mode::List);

    turn_to(m, static_cast<int>(Item::FactoryReset), menu::kItemCount);
    m.handle(kTap, 0);
    REQUIRE(m.mode() == Mode::ConfirmReset);
    CHECK_FALSE(m.action_chosen());  // The choice doesn't carry over, though the knob is on Reset.
    turn_to(m, 1, 2);
    turn_to(m, 0, 2);
    CHECK_FALSE(m.action_chosen());
    turn_to(m, 1, 2);
    CHECK(m.handle(kTap, 0) == Action::FactoryReset);
    CHECK(m.mode() == Mode::Closed);
}

TEST_CASE("menu: closes after 30 s without input, dropping an unsaved edit") {
    Menu m{Settings{}};
    open_at(m, Item::Brightness, 1000);
    m.handle(kTap, 1000);
    turn_to(m, 1, 4, 20'000);  // A knob change (at 20 s + kT) counts as input.
    m.tick(20'000 + kT + menu::kIdleCloseMs - 1);
    CHECK(m.mode() == Mode::Edit);
    m.knob(centre(1, 4) + 3, 25'000);  // Jitter within the zone is not input.
    m.tick(20'000 + kT + menu::kIdleCloseMs);
    CHECK(m.mode() == Mode::Closed);
    CHECK(m.settings().brightness == 3);
    CHECK(m.draft().brightness == 3);
}

TEST_CASE("menu: idle close works across the millisecond clock wrapping") {
    Menu m{Settings{}};
    const uint32_t t0 = UINT32_MAX - 1000;
    open_at(m, Item::TcChip, t0);
    m.tick(t0 + 5000);  // Wrapped: 3999.
    CHECK(m.mode() == Mode::List);
    m.tick(t0 + kT + menu::kIdleCloseMs);  // The last input was the knob reaching the row.
    CHECK(m.mode() == Mode::Closed);
}

TEST_CASE("menu: the restart prompt also closes when idle, without restarting") {
    Menu m{Settings{}};
    edit(m, Item::Channel);
    turn_to(m, 2, 3);
    REQUIRE(m.handle(kTap, 0) == Action::Save);
    turn_to(m, 1, 2);
    m.tick(kT + menu::kIdleCloseMs);
    CHECK(m.mode() == Mode::Closed);
    CHECK(m.settings().wifi_channel == 11);
}

TEST_CASE("menu: value text") {
    Settings s{};
    CHECK(text(Item::TcChip, s) == "MAX31855");
    s.tc_chip = TcChip::Max6675;
    CHECK(text(Item::TcChip, s) == "MAX6675");
    CHECK(text(Item::Offset, s) == "0.0 F");
    s.offset_deci_f = 15;
    CHECK(text(Item::Offset, s) == "+1.5 F");
    s.offset_deci_f = -100;
    CHECK(text(Item::Offset, s) == "-10.0 F");
    s.offset_deci_f = -5;
    CHECK(text(Item::Offset, s) == "-0.5 F");
    CHECK(text(Item::Channel, s) == "6");
    s.wifi_channel = 11;
    CHECK(text(Item::Channel, s) == "11");
    CHECK(text(Item::Brightness, s) == "4");
    CHECK(text(Item::Grounded, s) == "No");
    CHECK(text(Item::ShowPassword, s) == "Yes");
    CHECK(text(Item::Diagnostics, s).empty());
    CHECK(text(Item::FactoryReset, s).empty());
    CHECK(text(Item::Exit, s).empty());
    CHECK(menu::label(Item::Exit) == "Exit");
}

TEST_CASE("menu: every list row fits the screen with its widest value") {
    Settings widest{};
    widest.offset_deci_f = -100;
    widest.tx_power_qdbm = 52;  // "Medium"
    for (int i = 0; i < menu::kItemCount; ++i) {
        const auto item = static_cast<Item>(i);
        char buf[12];
        const int w = Framebuffer::text_width(menu::label(item)) +
                      Framebuffer::text_width(menu::value_text(item, widest, buf));
        CAPTURE(std::string(menu::label(item)));
        CHECK(w + 4 + Framebuffer::kGlyphAdvance <= Framebuffer::kWidth);  // Margins and a gap.
    }
}

// ---- Boot-time factory reset ---------------------------------------------------------------

TEST_CASE("boot reset: button not pressed boots normally") {
    menu::BootResetHold h;
    CHECK(h.update(false, 100) == menu::BootHold::Released);
    CHECK(h.update(true, 200) == menu::BootHold::Released);  // Stays released.
}

TEST_CASE("boot reset: held for 5 s resets, with a 5..1 countdown") {
    menu::BootResetHold h;
    const uint32_t t0 = 300;
    CHECK(h.update(true, t0) == menu::BootHold::Holding);
    CHECK(h.seconds_left() == 5);
    CHECK(h.update(true, t0 + 1) == menu::BootHold::Holding);
    CHECK(h.seconds_left() == 5);
    CHECK(h.update(true, t0 + 1000) == menu::BootHold::Holding);
    CHECK(h.seconds_left() == 4);
    CHECK(h.update(true, t0 + 4001) == menu::BootHold::Holding);
    CHECK(h.seconds_left() == 1);
    CHECK(h.update(true, t0 + menu::kBootResetHoldMs - 1) == menu::BootHold::Holding);
    CHECK(h.update(true, t0 + menu::kBootResetHoldMs) == menu::BootHold::Reset);
    CHECK(h.seconds_left() == 0);
    CHECK(h.update(false, t0 + 6000) == menu::BootHold::Reset);  // Sticky.
}

TEST_CASE("boot reset: letting go part way cancels it") {
    menu::BootResetHold h;
    CHECK(h.update(true, 0) == menu::BootHold::Holding);
    CHECK(h.update(true, 3000) == menu::BootHold::Holding);
    CHECK(h.update(false, 3010) == menu::BootHold::Holding);
    CHECK(h.update(false, 3010 + menu::kBootReleaseMs - 1) == menu::BootHold::Holding);
    CHECK(h.update(false, 3010 + menu::kBootReleaseMs) == menu::BootHold::Released);
    CHECK(h.update(true, 9000) == menu::BootHold::Released);
}

TEST_CASE("boot reset: a short glitch during the hold doesn't cancel it") {
    // Review of #23: one bad sample must not abort a reset staff are holding for.
    menu::BootResetHold h;
    CHECK(h.update(true, 0) == menu::BootHold::Holding);
    CHECK(h.update(false, 2000) == menu::BootHold::Holding);
    CHECK(h.update(false, 2040) == menu::BootHold::Holding);
    CHECK(h.update(true, 2060) == menu::BootHold::Holding);
    CHECK(h.update(true, menu::kBootResetHoldMs) == menu::BootHold::Reset);
}

// ---- Rendering -----------------------------------------------------------------------------

namespace {

ui::Inputs live_inputs() {
    ui::Inputs in;
    in.state.bt = core::DeciC{1000};
    in.state.fault = core::TcFault::None;
    in.state.stale = false;
    in.state.bt_updated_ms = 10'000;
    in.now_ms = 10'000;
    in.ssid = "CoffeeProbe-3FA2";
    in.password = "roastme123";
    return in;
}

Framebuffer draw(const ui::Inputs& in) {
    Framebuffer fb;
    ui::render(in, fb);
    return fb;
}

}  // namespace

TEST_CASE("menu screen: shown while open, TooHot still beats it") {
    Menu m{Settings{}};
    ui::Inputs in = live_inputs();
    in.menu = &m;
    CHECK(ui::choose_screen(in) == ui::Screen::Live);
    m.handle(kHold, 0);
    CHECK(ui::choose_screen(in) == ui::Screen::Menu);
    in.state.thermal = core::ThermalLevel::Critical;
    CHECK(ui::choose_screen(in) == ui::Screen::TooHot);
}

TEST_CASE("menu screen: every page draws something different") {
    Menu m{Settings{}};
    ui::Inputs in = live_inputs();
    in.menu = &m;
    const Framebuffer live = draw(in);

    m.knob(0, 0);
    m.handle(kHold, 0);
    settle(m, 0);
    const Framebuffer list = draw(in);
    CHECK(list != live);
    // The selected (first) row is a lit bar: its left margin pixel is on.
    CHECK(list.pixel(0, 12));
    CHECK_FALSE(list.pixel(0, 22));

    m.knob(centre(1, menu::kItemCount), kT);
    REQUIRE(m.cursor() == Item::Grounded);
    const Framebuffer list2 = draw(in);
    CHECK(list2 != list);
    CHECK(list2.pixel(0, 22));

    m.handle(kTap, 0);  // Grounded editor.
    const Framebuffer edit_page = draw(in);
    turn_to(m, 1, 2);
    const Framebuffer edited = draw(in);
    CHECK(edited != edit_page);  // The value, its marker and the "(not saved)" note changed.

    m.handle(kTap, 0);
    REQUIRE(m.mode() == Mode::RestartPrompt);
    const Framebuffer prompt = draw(in);
    CHECK(prompt != edited);
    turn_to(m, 1, 2);
    const Framebuffer prompt_restart = draw(in);
    CHECK(prompt_restart != prompt);  // The lit choice moved.
}

TEST_CASE("menu screen: the editor's position marker follows the value") {
    Menu m{Settings{}};
    ui::Inputs in = live_inputs();
    in.menu = &m;
    edit(m, Item::Brightness);
    m.knob(0, kT);
    const Framebuffer low = draw(in);
    CHECK(low.pixel(14, 34));  // Marker at the left end of the track (x 14..18, rows 34..38).
    m.knob(1000, kT);
    const Framebuffer high = draw(in);
    CHECK_FALSE(high.pixel(14, 34));
    CHECK(high.pixel(Framebuffer::kWidth - 14 - 1, 34));  // ...and at the right end.
}

TEST_CASE("menu screen: confirm page lights Keep, then Reset") {
    Menu m{Settings{}};
    ui::Inputs in = live_inputs();
    in.menu = &m;
    open_at(m, Item::FactoryReset);
    m.handle(kTap, 0);
    const Framebuffer keep = draw(in);
    CHECK(keep.pixel(4, 33));        // Left box lit.
    CHECK_FALSE(keep.pixel(68, 33));  // Right box dark.
    turn_to(m, 1, 2);
    const Framebuffer reset = draw(in);
    CHECK_FALSE(reset.pixel(4, 33));
    CHECK(reset.pixel(68, 33));
}

TEST_CASE("menu screen: the list scrolls to keep the cursor visible") {
    Menu m{Settings{}};
    ui::Inputs in = live_inputs();
    in.menu = &m;
    open_at(m, Item::Exit);
    const Framebuffer fb = draw(in);
    CHECK(fb.pixel(0, 52));  // Bottom row lit.
}

TEST_CASE("menu screen: diagnostics handles missing temperatures and a long version") {
    Menu m{Settings{}};
    ui::Inputs in = live_inputs();
    in.menu = &m;
    in.version = "v0.1.0-mvp-12-gabcdef0-dirty";
    in.state.cold_junction = std::nullopt;
    in.state.die = core::DeciC{525};
    in.state.uptime_s = 3 * 3600 + 7 * 60;
    open_at(m, Item::Diagnostics);
    m.handle(kTap, 0);
    m.knob(0, kT);  // Page 1, which shows the temperatures.
    REQUIRE(m.diagnostics_page() == 0);
    const Framebuffer fb = draw(in);
    in.state.cold_junction = core::DeciC{300};
    const Framebuffer fb2 = draw(in);
    CHECK(fb != fb2);
}

TEST_CASE("top bar: password hidden when the setting is off") {
    ui::Inputs in = live_inputs();
    in.show_password = false;
    in.now_ms = 0;
    in.state.bt_updated_ms = 0;
    const Framebuffer name_phase = draw(in);
    in.now_ms = ui::kJoinAlternateMs;
    in.state.bt_updated_ms = ui::kJoinAlternateMs;
    const Framebuffer password_phase = draw(in);
    CHECK(name_phase == password_phase);

    in.show_password = true;
    const Framebuffer shown = draw(in);
    CHECK(shown != password_phase);
}

TEST_CASE("boot reset screen: countdown digits differ, done message differs") {
    Framebuffer five;
    Framebuffer four;
    Framebuffer done;
    ui::render_boot_reset(menu::BootHold::Holding, 5, five);
    ui::render_boot_reset(menu::BootHold::Holding, 4, four);
    ui::render_boot_reset(menu::BootHold::Reset, 0, done);
    CHECK(five != four);
    CHECK(done != four);
}

TEST_CASE("diagnostics pages 2 and 3: restarts, crash record, address, memory") {
    Menu m{Settings{}};
    ui::Inputs in = live_inputs();
    in.menu = &m;
    open_at(m, Item::Diagnostics);
    m.handle(kTap, 0);
    const Framebuffer page1 = draw(in);
    turn_to(m, 1, 3);
    const Framebuffer page2 = draw(in);
    CHECK(page2 != page1);
    in.state.reset_cause = core::ResetCause::Brownout;
    in.state.boots = 4;
    in.state.brownouts = 2;
    in.state.crashes = 1;
    const Framebuffer page2_counts = draw(in);
    CHECK(page2_counts != page2);
    in.state.crash_record = core::CrashRecord::Saved;
    const Framebuffer page2_record = draw(in);
    CHECK(page2_record != page2_counts);
    in.state.crash_record = core::CrashRecord::Damaged;
    const Framebuffer page2_damaged = draw(in);
    CHECK(page2_damaged != page2_record);

    turn_to(m, 2, 3);
    const Framebuffer unmeasured = draw(in);
    CHECK(unmeasured != page2_record);
    in.address = "192.168.4.1";
    const Framebuffer addressed = draw(in);
    in.state.modbus_clients = 2;
    const Framebuffer two_links = draw(in);
    CHECK(two_links != addressed);
    in.state.min_free_heap = 150 * 1024;
    in.state.min_stack_free = 1200;
    const Framebuffer measured = draw(in);
    CHECK(measured != unmeasured);
}

TEST_CASE("top bar: the power warning alternates with the connection line") {
    ui::Inputs in = live_inputs();
    in.state.power_warning = true;
    in.now_ms = 0;
    in.state.bt_updated_ms = 0;
    const Framebuffer even = draw(in);
    in.now_ms = ui::kJoinAlternateMs;
    in.state.bt_updated_ms = ui::kJoinAlternateMs;
    const Framebuffer odd = draw(in);
    CHECK(odd.pixel(0, 0));         // Lit bar on the warning phase.
    CHECK_FALSE(even.pixel(0, 0));  // The normal top line on the other phase.

    // Overheat beats it on both phases.
    in.state.thermal = core::ThermalLevel::Warn;
    const Framebuffer hot_odd = draw(in);
    in.state.power_warning = false;
    const Framebuffer hot_only = draw(in);
    CHECK(hot_odd == hot_only);
}

TEST_CASE("menu: a knob still settling when a page opens doesn't pick up (Codex review)") {
    Menu m{Settings{}};
    open_at(m, Item::FactoryReset);
    m.handle(kTap, 1000);  // Confirm page opens at 1000 ms, the filtered knob still moving.
    REQUIRE(m.mode() == Mode::ConfirmReset);
    for (uint16_t p = 880; p <= 940; p += 10) {
        m.knob(p, 1000 + (p - 880) * 2);  // Catching up over 120 ms.
    }
    CHECK_FALSE(m.action_chosen());
    m.knob(940, 1000 + kT);  // Settled; the anchor is where it stopped.
    m.knob(970, 1000 + kT + 50);
    CHECK_FALSE(m.action_chosen());
    CHECK(m.handle(kTap, 1500) == Action::None);  // Keep: nothing erased.
    CHECK(m.mode() == Mode::List);

    m.knob(centre(static_cast<int>(Item::FactoryReset), menu::kItemCount), 1600);
    REQUIRE(m.cursor() == Item::FactoryReset);
    m.handle(kTap, 2000);
    REQUIRE(m.mode() == Mode::ConfirmReset);
    settle(m, 970, 2000 + kT);
    m.knob(970 - core::kKnobPickup, 2000 + kT + 10);  // A real turn on this page...
    CHECK(m.action_chosen());                         // ...still on the Reset side.
}

TEST_CASE("menu: knob readings that failed while a page opened don't count as a turn") {
    Menu m{Settings{}};
    open_at(m, Item::FactoryReset);
    m.handle(kTap, 1000);
    REQUIRE(m.mode() == Mode::ConfirmReset);
    // No readings for 500 ms (ADC errors), then the filter's catch-up arrives.
    m.knob(1000, 1500);
    m.knob(1000, 1510);
    CHECK_FALSE(m.action_chosen());
    settle(m, 1000, 1520);
    CHECK_FALSE(m.action_chosen());
    m.knob(1000 - core::kKnobPickup, 1700);
    CHECK(m.action_chosen());  // A real turn afterwards still works.
}
