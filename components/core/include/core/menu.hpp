#pragma once

#include <cstdint>
#include <string_view>

#include "core/button.hpp"
#include "core/knob.hpp"
#include "core/settings.hpp"

// The settings menu (#23): a pure state machine driven by one button and a knob (D-014), so
// every path is host-tested. The UI task feeds it the button's presses, the knob's position and
// the clock, draws it (core::ui), and carries out the Action it returns (save to NVS, restart,
// factory reset).
//
// The knob chooses (a row, a value, a page, Keep/Reset); a short press selects or saves; a long
// press goes back or cancels. The knob is a potentiometer, so its position is absolute. The list
// and the diagnostics pages show where it points as soon as they open (#64). An editor and the
// Keep/Reset and Later/Restart prompts show the saved value or the safe choice until the knob
// has been turned kKnobPickup ("pickup"), then follow it, so opening a page never changes a
// setting or arms an action by itself.
namespace core::menu {

// In display order: the knob's counter-clockwise end is the top of the list.
enum class Item : uint8_t {
    TcChip,
    Grounded,
    Offset,
    Channel,
    TxPower,
    Brightness,
    Flip,
    ShowPassword,
    Diagnostics,
    FactoryReset,
    Exit,
};
inline constexpr uint8_t kItemCount = 11;

enum class Mode : uint8_t {
    Closed,         // Normal screens. Holding the button opens the menu; the knob does nothing.
    List,           // The item list, cursor where the knob points; press opens, hold closes.
    Edit,           // One setting, full screen: knob changes it, press saves, hold cancels.
    Diagnostics,    // Read-only, three pages, the one the knob points at; any press goes back.
    ConfirmReset,   // Keep / Reset, Keep chosen until the knob picks Reset. Press acts.
    RestartPrompt,  // Later / Restart, Later chosen until the knob picks Restart. Press acts.
};

enum class Action : uint8_t {
    None,
    Save,          // Persist settings() and apply what can change while running.
    Restart,       // Restart the probe (settings() is already saved).
    FactoryReset,  // Erase the saved settings and restart.
};

// For this long after a page opens, the knob's starting point follows it: the filtered position
// may still be catching up with a turn made on the previous page (about 50 ms for most of it,
// 200 ms to within a few steps), and that catch-up must not count as a turn on this page
// (Codex review: it could arm Reset with no turn on the confirm page).
inline constexpr uint32_t kKnobSettleMs = 200;
// ...and for at least this many knob readings, so readings that failed during the window can't
// leave the first good one counting as a turn (20 readings = 200 ms at the 10 ms poll).
inline constexpr uint8_t kKnobSettleSamples = 20;
// The menu closes by itself after this long without a press or a knob change; an unsaved edit
// is dropped.
inline constexpr uint32_t kIdleCloseMs = 30'000;
// Offset: -10.0 .. +10.0 F in 0.5 F steps, 41 knob positions (about 6 degrees each). Finer
// steps would be too fiddly on a knob, and 0.5 F is about the chips' 0.25 C resolution.
inline constexpr int16_t kOffsetStep = 5;
inline constexpr int16_t kOffsetLimit = 100;  // +-10.0 F, the range settings accept.
// Wi-Fi power choices in quarter-dBm; 0 lets the board choose. The net driver still caps the
// value at the board's limit, so "High" on a board with a weak regulator stays safe.
inline constexpr uint8_t kTxPowerChoices[] = {0, 32, 52, 78};  // Auto, 8, 13, 19.5 dBm.
inline constexpr uint8_t kChannelChoices[] = {1, 6, 11};
inline constexpr uint8_t kDiagnosticsPages = 3;

// True for settings that only take effect after a restart (they configure Wi-Fi or the
// thermocouple driver at boot).
bool needs_restart(Item item);
std::string_view label(Item item);
// The value as shown in the list and the editor, e.g. "MAX31855", "+1.5 F", "Auto".
// Writes into buf when it needs formatting; the result is valid while buf lives.
std::string_view value_text(Item item, const Settings& s, char (&buf)[12]);
// How many knob positions the item's editor has (0 for Diagnostics, Factory reset and Exit).
uint8_t choice_count(Item item);
// Which of those positions the value is at, or the nearest one for a value the menu doesn't
// offer (a channel or power from another firmware version). For the editor's position bar.
uint8_t choice_index(Item item, const Settings& s);

class Menu {
   public:
    explicit Menu(const Settings& saved) : saved_(saved), draft_(saved) {}

    // A button press (short or long). Returns what the UI task must do.
    Action handle(ButtonEvent event, uint32_t now_ms);
    // The knob's filtered position (0..kKnobMax). Call every poll, also while closed, so the
    // menu knows where the knob is when it opens.
    void knob(uint16_t position, uint32_t now_ms);
    // Call regularly (every UI frame). Closes the menu after kIdleCloseMs without input.
    void tick(uint32_t now_ms);
    // Closes without saving (e.g. the probe is about to sleep because it is too hot).
    void close();

    Mode mode() const { return mode_; }
    Item cursor() const { return cursor_; }
    // 0..2 while in Diagnostics (0 = for staff, 1 = restarts and power, 2 = address and memory).
    uint8_t diagnostics_page() const { return diagnostics_page_; }
    // ConfirmReset / RestartPrompt: whether the knob has picked the action (Reset, Restart)
    // rather than the safe choice (Keep, Later).
    bool action_chosen() const { return action_chosen_; }
    // What is saved: after Action::Save this is what to persist and apply.
    const Settings& settings() const { return saved_; }
    // The value being edited (equal to settings() outside Edit).
    const Settings& draft() const { return draft_; }

   private:
    void enter(Mode mode, uint32_t now_ms);
    Action handle_list(ButtonEvent event);
    Action handle_edit(ButtonEvent event);
    uint8_t zone_count() const;
    void choose(uint8_t zone);

    Settings saved_;
    Settings draft_;
    Mode mode_{Mode::Closed};
    Item cursor_{Item::TcChip};
    uint32_t last_input_ms_{0};
    uint8_t diagnostics_page_{0};
    bool action_chosen_{false};
    // The knob: its last position, where it was when the page opened, whether it is choosing
    // (from the start on the list and diagnostics, after pickup elsewhere), and the zone it last
    // chose.
    bool knob_seen_{false};
    uint16_t knob_position_{0};
    bool anchored_{false};
    uint16_t knob_anchor_{0};
    uint32_t entered_ms_{0};
    uint8_t settle_samples_{0};
    bool knob_live_{false};
    uint8_t zone_{kNoZone};
    // Where the knob last counted as input for the idle close (every kKnobPickup of travel).
    bool activity_primed_{false};
    uint16_t activity_ref_{0};
};


// Factory reset at power-on: the button held from boot for this long resets the settings. A way back
// from settings that make the probe hard to use (a flipped screen, the wrong chip).
inline constexpr uint32_t kBootResetHoldMs = 5000;
// The button must read released this long to cancel, so a contact glitch during the hold doesn't.
inline constexpr uint32_t kBootReleaseMs = 60;

enum class BootHold : uint8_t {
    Holding,   // The button is still down; keep showing the countdown.
    Released,  // The button was let go (or never pressed): boot normally.
    Reset,     // Held the whole time: erase the settings.
};

class BootResetHold {
   public:
    // Call every poll (about every 20 ms) from the first moment of boot with the raw button level.
    // Up at the first call releases at once; later, it must stay up kBootReleaseMs to cancel.
    // Once the result is Released or Reset it stays there.
    BootHold update(bool pressed, uint32_t now_ms);
    // Whole seconds left for the on-screen countdown: 5, 4, 3, 2, 1.
    uint8_t seconds_left() const;

   private:
    BootHold result_{BootHold::Holding};
    bool started_{false};
    uint32_t start_ms_{0};
    uint32_t elapsed_ms_{0};
    bool releasing_{false};
    uint32_t release_ms_{0};
};

}  // namespace core::menu
