#include "core/menu.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iterator>

namespace core::menu {
namespace {

// Index of value in choices, or -1 if it is not one of them (a value written by another
// firmware version, still valid for the settings model).
template <std::size_t N>
int index_of(const uint8_t (&choices)[N], uint8_t value) {
    for (std::size_t i = 0; i < N; ++i) {
        if (choices[i] == value) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// The choice nearest to value, for a value the menu doesn't offer.
template <std::size_t N>
uint8_t nearest_index(const uint8_t (&choices)[N], uint8_t value) {
    std::size_t best = 0;
    for (std::size_t i = 1; i < N; ++i) {
        const int d = std::abs(static_cast<int>(choices[i]) - value);
        if (d < std::abs(static_cast<int>(choices[best]) - value)) {
            best = i;
        }
    }
    return static_cast<uint8_t>(best);
}

constexpr uint8_t kOffsetChoices = 2 * kOffsetLimit / kOffsetStep + 1;  // 41

}  // namespace

bool needs_restart(Item item) {
    // Wi-Fi is configured once at boot, and so are the thermocouple driver and its decoder.
    switch (item) {
        case Item::TcChip:
        case Item::Grounded:
        case Item::Channel:
        case Item::TxPower:
            return true;
        default:
            return false;
    }
}

std::string_view label(Item item) {
    switch (item) {
        case Item::TcChip:
            return "Probe chip";
        case Item::Grounded:
            return "Grounded tip";
        case Item::Offset:
            return "Offset";
        case Item::Channel:
            return "Wi-Fi channel";
        case Item::TxPower:
            return "Wi-Fi power";
        case Item::Brightness:
            return "Brightness";
        case Item::Flip:
            return "Flip screen";
        case Item::ShowPassword:
            return "Show password";
        case Item::Diagnostics:
            return "Diagnostics";
        case Item::FactoryReset:
            return "Factory reset";
        case Item::Exit:
            return "Exit";
    }
    return "?";
}

std::string_view value_text(Item item, const Settings& s, char (&buf)[12]) {
    switch (item) {
        case Item::TcChip:
            return s.tc_chip == TcChip::Max6675 ? "MAX6675" : "MAX31855";
        case Item::Grounded:
            return s.grounded_probe ? "Yes" : "No";
        case Item::Offset: {
            const int v = s.offset_deci_f;
            const int mag = v < 0 ? -v : v;
            const char* sign = v > 0 ? "+" : (v < 0 ? "-" : "");
            const int n = std::snprintf(buf, sizeof(buf), "%s%d.%d F", sign, mag / 10, mag % 10);
            return {buf, static_cast<std::size_t>(std::clamp(n, 0, 11))};
        }
        case Item::Channel: {
            const int n =
                std::snprintf(buf, sizeof(buf), "%u", static_cast<unsigned>(s.wifi_channel));
            return {buf, static_cast<std::size_t>(std::clamp(n, 0, 11))};
        }
        case Item::TxPower:
            switch (index_of(kTxPowerChoices, s.tx_power_qdbm)) {
                case 0:
                    return "Auto";
                case 1:
                    return "Low";
                case 2:
                    return "Medium";
                case 3:
                    return "High";
                default:
                    return "Custom";
            }
        case Item::Brightness: {
            // Stored 0..3, shown 1..4: "0" would read as "off".
            const int n =
                std::snprintf(buf, sizeof(buf), "%u", static_cast<unsigned>(s.brightness) + 1u);
            return {buf, static_cast<std::size_t>(std::clamp(n, 0, 11))};
        }
        case Item::Flip:
            return s.display_flip ? "Yes" : "No";
        case Item::ShowPassword:
            return s.show_password ? "Yes" : "No";
        case Item::Diagnostics:
        case Item::FactoryReset:
        case Item::Exit:
            return {};
    }
    return {};
}

uint8_t choice_count(Item item) {
    switch (item) {
        case Item::TcChip:
        case Item::Grounded:
        case Item::Flip:
        case Item::ShowPassword:
            return 2;
        case Item::Offset:
            return kOffsetChoices;
        case Item::Channel:
            return static_cast<uint8_t>(std::size(kChannelChoices));
        case Item::TxPower:
            return static_cast<uint8_t>(std::size(kTxPowerChoices));
        case Item::Brightness:
            return 4;
        case Item::Diagnostics:
        case Item::FactoryReset:
        case Item::Exit:
            return 0;
    }
    return 0;
}

uint8_t choice_index(Item item, const Settings& s) {
    switch (item) {
        case Item::TcChip:
            return s.tc_chip == TcChip::Max6675 ? 1 : 0;
        case Item::Grounded:
            return s.grounded_probe ? 1 : 0;
        case Item::Flip:
            return s.display_flip ? 1 : 0;
        case Item::ShowPassword:
            return s.show_password ? 1 : 0;
        case Item::Offset: {
            // Nearest 0.5 F step; a saved +1.3 F sits nearest +1.5 F.
            const int v = std::clamp<int>(s.offset_deci_f, -kOffsetLimit, kOffsetLimit);
            return static_cast<uint8_t>((v + kOffsetLimit + kOffsetStep / 2) / kOffsetStep);
        }
        case Item::Channel:
            return nearest_index(kChannelChoices, s.wifi_channel);
        case Item::TxPower:
            return nearest_index(kTxPowerChoices, s.tx_power_qdbm);
        case Item::Brightness:
            return std::min<uint8_t>(s.brightness, 3);
        case Item::Diagnostics:
        case Item::FactoryReset:
        case Item::Exit:
            return 0;
    }
    return 0;
}

namespace {

// The knob is a potentiometer, so where it points is the choice: pages that only move around
// (the list, the diagnostics pages) show it from the moment they open (#64). Pages that change
// something (an editor, the Keep/Reset and Later/Restart prompts) wait for a turn ("pickup"),
// so opening one never changes a setting or arms an action by itself.
bool follows_knob_at_once(Mode mode) { return mode == Mode::List || mode == Mode::Diagnostics; }

}  // namespace

void Menu::enter(Mode mode, uint32_t now_ms) {
    mode_ = mode;
    entered_ms_ = now_ms;
    settle_samples_ = 0;
    anchored_ = knob_seen_;
    knob_anchor_ = knob_position_;
    knob_live_ = follows_knob_at_once(mode);
    activity_primed_ = knob_seen_;
    activity_ref_ = knob_position_;
    zone_ = kNoZone;
    action_chosen_ = false;
    if (knob_live_ && knob_seen_) {
        // Drawn at the knob's position from the first frame, not after the next reading.
        zone_ = knob_zone(knob_position_, zone_count(), kNoZone);
        choose(zone_);
    }
}

Action Menu::handle(ButtonEvent event, uint32_t now_ms) {
    if (mode_ == Mode::Closed) {
        // Only a long press opens the menu, so a stray tap during a roast never hides the
        // temperature.
        if (event == ButtonEvent::Long) {
            cursor_ = Item::TcChip;
            draft_ = saved_;
            last_input_ms_ = now_ms;
            enter(Mode::List, last_input_ms_);
        }
        return Action::None;
    }
    last_input_ms_ = now_ms;
    switch (mode_) {
        case Mode::List:
            return handle_list(event);
        case Mode::Edit:
            return handle_edit(event);
        case Mode::Diagnostics:
            enter(Mode::List, last_input_ms_);  // Any press goes back.
            return Action::None;
        case Mode::ConfirmReset:
            // Reset only with the knob on "Reset" and a short press: two deliberate steps.
            if (event == ButtonEvent::Short && action_chosen_) {
                close();
                return Action::FactoryReset;
            }
            enter(Mode::List, last_input_ms_);
            return Action::None;
        case Mode::RestartPrompt:
            // Restart only with the knob on "Restart" and a short press, so a double tap while
            // saving can't restart the probe mid-roast. Otherwise the saved value waits for the
            // next power-on.
            if (event == ButtonEvent::Short && action_chosen_) {
                close();
                return Action::Restart;
            }
            enter(Mode::List, last_input_ms_);
            return Action::None;
        case Mode::Closed:
            break;
    }
    return Action::None;
}

Action Menu::handle_list(ButtonEvent event) {
    if (event == ButtonEvent::Long || cursor_ == Item::Exit) {
        close();
        return Action::None;
    }
    if (cursor_ == Item::Diagnostics) {
        diagnostics_page_ = 0;
        enter(Mode::Diagnostics, last_input_ms_);
    } else if (cursor_ == Item::FactoryReset) {
        enter(Mode::ConfirmReset, last_input_ms_);
    } else {
        draft_ = saved_;
        enter(Mode::Edit, last_input_ms_);
    }
    return Action::None;
}

Action Menu::handle_edit(ButtonEvent event) {
    if (event == ButtonEvent::Long || draft_ == saved_) {
        // A hold cancels; a press with nothing changed has nothing to write.
        draft_ = saved_;
        enter(Mode::List, last_input_ms_);
        return Action::None;
    }
    saved_ = draft_;
    enter(needs_restart(cursor_) ? Mode::RestartPrompt : Mode::List, last_input_ms_);
    return Action::Save;
}

uint8_t Menu::zone_count() const {
    switch (mode_) {
        case Mode::List:
            return kItemCount;
        case Mode::Edit:
            return choice_count(cursor_);
        case Mode::Diagnostics:
            return kDiagnosticsPages;
        case Mode::ConfirmReset:
        case Mode::RestartPrompt:
            return 2;
        case Mode::Closed:
            break;
    }
    return 0;
}

void Menu::knob(uint16_t position, uint32_t now_ms) {
    knob_seen_ = true;
    knob_position_ = std::min(position, kKnobMax);
    if (mode_ == Mode::Closed) {
        return;
    }
    // A real turn keeps the menu open even when it stays within one row or value (Codex review:
    // the list no longer has a pickup turn that counted as input).
    if (!activity_primed_) {
        activity_primed_ = true;
        activity_ref_ = knob_position_;
    } else if (std::abs(static_cast<int>(knob_position_) - activity_ref_) >= kKnobPickup) {
        activity_ref_ = knob_position_;
        last_input_ms_ = now_ms;
    }
    if (!anchored_) {
        // The first reading since this page opened (the knob was never read before).
        anchored_ = true;
        knob_anchor_ = knob_position_;
    }
    if (!knob_live_ &&
        (now_ms - entered_ms_ < kKnobSettleMs || settle_samples_ < kKnobSettleSamples)) {
        ++settle_samples_;
        knob_anchor_ = knob_position_;  // Still settling from the previous page.
        return;
    }
    if (!knob_live_) {
        const int moved = std::abs(static_cast<int>(knob_position_) - knob_anchor_);
        if (moved < kKnobPickup) {
            return;
        }
        knob_live_ = true;
    }
    const uint8_t zones = zone_count();
    if (zones == 0) {
        return;
    }
    // A page that follows the knob at once may open while the filtered position is still
    // catching up with a turn made on the previous page. Until it has settled (the same time and
    // reading count as pickup), track the plain zone, so hysteresis can't hold a row the knob has
    // already left (Codex review).
    const bool settling = now_ms - entered_ms_ < kKnobSettleMs ||
                          settle_samples_ < kKnobSettleSamples;
    if (settling && settle_samples_ < kKnobSettleSamples) {
        ++settle_samples_;
    }
    const uint8_t zone = knob_zone(knob_position_, zones, settling ? kNoZone : zone_);
    if (zone == zone_) {
        return;
    }
    zone_ = zone;
    last_input_ms_ = now_ms;
    choose(zone);
}

void Menu::choose(uint8_t zone) {
    switch (mode_) {
        case Mode::List:
            cursor_ = static_cast<Item>(zone);
            return;
        case Mode::Diagnostics:
            diagnostics_page_ = zone;
            return;
        case Mode::ConfirmReset:
        case Mode::RestartPrompt:
            action_chosen_ = zone == 1;  // The clockwise half.
            return;
        case Mode::Edit:
            break;
        case Mode::Closed:
            return;
    }
    Settings& d = draft_;
    switch (cursor_) {
        case Item::TcChip:
            d.tc_chip = zone == 1 ? TcChip::Max6675 : TcChip::Max31855;
            break;
        case Item::Grounded:
            d.grounded_probe = zone == 1;
            break;
        case Item::Offset:
            d.offset_deci_f = static_cast<int16_t>(-kOffsetLimit + zone * kOffsetStep);
            break;
        case Item::Channel:
            d.wifi_channel = kChannelChoices[zone];
            break;
        case Item::TxPower:
            d.tx_power_qdbm = kTxPowerChoices[zone];
            break;
        case Item::Brightness:
            d.brightness = zone;
            break;
        case Item::Flip:
            d.display_flip = zone == 1;
            break;
        case Item::ShowPassword:
            d.show_password = zone == 1;
            break;
        case Item::Diagnostics:
        case Item::FactoryReset:
        case Item::Exit:
            break;
    }
}

void Menu::tick(uint32_t now_ms) {
    if (mode_ != Mode::Closed && now_ms - last_input_ms_ >= kIdleCloseMs) {
        close();
    }
}

void Menu::close() {
    draft_ = saved_;
    enter(Mode::Closed, last_input_ms_);
}

BootHold BootResetHold::update(bool pressed, uint32_t now_ms) {
    if (result_ != BootHold::Holding) {
        return result_;
    }
    if (!started_) {
        started_ = true;
        start_ms_ = now_ms;
        if (!pressed) {
            result_ = BootHold::Released;  // A normal boot: no delay.
            return result_;
        }
    }
    if (!pressed) {
        if (!releasing_) {
            releasing_ = true;
            release_ms_ = now_ms;
        }
        if (now_ms - release_ms_ >= kBootReleaseMs) {
            result_ = BootHold::Released;
            return result_;
        }
    } else {
        releasing_ = false;
    }
    if (pressed && now_ms - start_ms_ >= kBootResetHoldMs) {
        result_ = BootHold::Reset;
    }
    elapsed_ms_ = now_ms - start_ms_;
    return result_;
}

uint8_t BootResetHold::seconds_left() const {
    if (elapsed_ms_ >= kBootResetHoldMs) {
        return 0;
    }
    // Rounded up: the countdown shows 5, 4, 3, 2, 1, never 0 while still holding.
    return static_cast<uint8_t>((kBootResetHoldMs - elapsed_ms_ + 999) / 1000);
}

}  // namespace core::menu
