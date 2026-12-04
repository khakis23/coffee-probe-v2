#include "tasks.hpp"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>

#include "board/board.hpp"
#include "controls/controls.hpp"
#include "core/boot_record.hpp"
#include "core/burn_in.hpp"
#include "core/menu.hpp"
#include "core/register_publish.hpp"
#include "core/sensor_pipeline.hpp"
#include "core/thermal.hpp"
#include "core/ui.hpp"
#include "display/display.hpp"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "health/health.hpp"
#include "sdkconfig.h"
#include "net/modbus_server.hpp"
#include "net/net.hpp"
#include "net/softap_config.hpp"
#include "state/state_store.hpp"
#include "storage/storage.hpp"
#include "thermocouple/thermocouple.hpp"

namespace {

constexpr const char* kTag = "probe_tasks";
constexpr int64_t kHeartbeatIntervalUs = 10'000'000;

// Initial sizes in bytes. Check the high-water mark on hardware and keep >= 25 % free.
constexpr uint32_t kSensorStackBytes = 4096;
constexpr uint32_t kNetStackBytes = 4096;
constexpr uint32_t kUiStackBytes = 4096;
constexpr uint32_t kHealthStackBytes = 3072;
static_assert(sizeof(StackType_t) == 1);  // ESP-IDF's ESP32-C3 port uses byte-sized stack entries.

alignas(portBYTE_ALIGNMENT) StackType_t sensor_stack[kSensorStackBytes];
alignas(portBYTE_ALIGNMENT) StackType_t net_stack[kNetStackBytes];
alignas(portBYTE_ALIGNMENT) StackType_t ui_stack[kUiStackBytes];
alignas(portBYTE_ALIGNMENT) StackType_t health_stack[kHealthStackBytes];

// What this boot runs with; set by start_tasks() before any task starts, then read-only. The
// menu's copy (in the UI task) is the one that changes.
core::Settings boot_settings{};
// The calibration offset (tenths of a degree F): written by the UI task when the menu saves
// it, applied by the sensor task from its next sample.
std::atomic<int16_t> offset_deci_f{0};
// Liveness (#25): the sensor and net tasks count their rounds; the health task checks that
// both keep moving.
std::atomic<uint32_t> sensor_rounds{0};
std::atomic<uint32_t> net_rounds{0};

// The converter and grounded mode were set with thermocouple::configure() before the tasks.
core::SensorPipeline sensor_pipeline{core::SensorConfig{}};

const char* fault_name(core::TcFault fault) {
    switch (fault) {
        case core::TcFault::None:
            return "ok";
        case core::TcFault::Open:
            return "probe open";
        case core::TcFault::ShortGnd:
            return "short to GND";
        case core::TcFault::ShortVcc:
            return "short to VCC";
        case core::TcFault::BusError:
            return "bus error";
    }
    return "unknown";
}

void sensor_init() {
    const esp_err_t error = thermocouple::init();
    if (error != ESP_OK) {
        ESP_LOGW(kTag, "%s initialization failed: %s", thermocouple::chip_name(),
                 esp_err_to_name(error));
    }
}

void sensor_step() {
    sensor_rounds.fetch_add(1, std::memory_order_relaxed);
    static core::TcFault previous_fault = core::TcFault::BusError;
    static int32_t applied_offset = INT32_MIN;  // Not a valid offset: applies on the first step.

    const int16_t offset = offset_deci_f.load(std::memory_order_relaxed);
    if (offset != applied_offset) {
        sensor_pipeline.set_calibration_offset(core::offset_deci_c(offset));
        applied_offset = offset;
    }

    const auto reading = thermocouple::read();
    const int64_t now_us = esp_timer_get_time();
    const auto now_ms = static_cast<uint32_t>(now_us / 1000);
    sensor_pipeline.feed(reading, now_ms);
    const auto out = sensor_pipeline.output(now_ms);
    const auto uptime_s = static_cast<uint32_t>(now_us / 1'000'000);
    state::update([&out, uptime_s](core::ProbeState& s) {
        s.bt = out.bt;
        s.fault = out.fault;
        s.stale = out.stale;
        s.bt_updated_ms = out.bt_updated_ms;
        s.cold_junction = out.cold_junction;
        s.uptime_s = uptime_s;
    });

    // One INFO line per second with the sample count, so the default log level shows both the
    // published temperature and that sampling runs at 4 Hz without printing every sample.
    static uint32_t samples_this_second = 0;
    static int64_t last_summary_us = now_us;
    ++samples_this_second;
    if (reading.fault != core::TcFault::None) {
        ESP_LOGD(kTag, "thermocouple sample fault %s", fault_name(reading.fault));
    }
    if (now_us - last_summary_us >= 1'000'000) {
        if (out.fault == core::TcFault::None && !out.stale) {
            const int32_t bt_f = core::to_f(out.bt).v;  // Tenths of a degree, printed without floats.
            const char* sign = bt_f < 0 ? "-" : "";
            const int32_t abs_f = bt_f < 0 ? -bt_f : bt_f;
            ESP_LOGI(kTag, "BT %s%ld.%ld F, %lu samples/s", sign, static_cast<long>(abs_f / 10),
                     static_cast<long>(abs_f % 10), static_cast<unsigned long>(samples_this_second));
        } else {
            // Never print a held value next to a fault: it reads like a real temperature.
            ESP_LOGI(kTag, "BT --, %s%s, %lu samples/s", fault_name(out.fault),
                     out.stale ? ", stale" : "", static_cast<unsigned long>(samples_this_second));
        }
        samples_this_second = 0;
        last_summary_us = now_us;
    }
    if (out.fault != previous_fault) {
        ESP_LOGW(kTag, "thermocouple fault changed from %s to %s", fault_name(previous_fault),
                 fault_name(out.fault));
        previous_fault = out.fault;
    }
}

void net_init() {
    // start() logs failures and service() retries.
    (void)net::modbus::start();
}

void net_step() {
    net_rounds.fetch_add(1, std::memory_order_relaxed);
    constexpr uint32_t kPublishPeriodMs = 250;
    const auto now_ms = static_cast<uint32_t>(esp_timer_get_time() / 1000);
    static uint32_t next_publish_ms = now_ms;
    static const uint16_t firmware_version =
        core::firmware_version_from(esp_app_get_description()->version);
    const uint32_t publish_lateness_ms = now_ms - next_publish_ms;
    if (publish_lateness_ms <= INT32_MAX) {
        next_publish_ms = now_ms + kPublishPeriodMs - publish_lateness_ms % kPublishPeriodMs;
        core::ProbeState snapshot;
        // A state lock timeout leaves the default fault/stale snapshot in place: Artisan sees -1
        // rather than a held value. build_registers re-checks the reading's age itself.
        (void)state::snapshot(snapshot);
        const auto snapshot_ms = static_cast<uint32_t>(esp_timer_get_time() / 1000);
        net::modbus::publish(core::build_registers(snapshot, snapshot_ms, firmware_version));
    }

    net::modbus::service(now_ms, 0);
    const uint8_t wifi_clients = net::client_count();
    const uint8_t modbus_clients = net::modbus::client_count();
    const uint32_t last_request_ms = net::modbus::last_request_ms();
    state::update([=](core::ProbeState& s) {
        s.wifi_clients = wifi_clients;
        s.modbus_clients = modbus_clients;
        s.modbus_last_request_ms = last_request_ms;
    });
}

// The UI task runs every 10 ms for the controls (the debouncer needs 10 ms polls) and redraws
// every 100 ms, or at once after a press so the menu feels immediate.
constexpr uint32_t kUiPeriodMs = 10;
constexpr uint32_t kRenderPeriodMs = 100;

void ui_init() {
    (void)controls::init();  // Logs its own errors; the temperature screens work without it.
    display::configure(boot_settings.brightness, boot_settings.display_flip);
    // The driver logs the error and rate-limits its warnings across retries.
    if (display::init() != ESP_OK) {
        ESP_LOGD(kTag, "UI will retry display initialization");
    }
}

// Carries out what the menu asked for. Saving runs here, on the UI task: an NVS write takes
// tens of milliseconds, well inside the task watchdog, and Artisan's link is on another task.
void carry_out(core::menu::Action action, const core::menu::Menu& menu) {
    switch (action) {
        case core::menu::Action::None:
            return;
        case core::menu::Action::Save: {
            const core::Settings& s = menu.settings();
            if (const esp_err_t error = storage::save(s); error != ESP_OK) {
                // The change still applies until the next restart; it just isn't kept.
                ESP_LOGE(kTag, "Saving settings failed: %s", esp_err_to_name(error));
            } else {
                ESP_LOGI(kTag, "settings saved");
            }
            // Brightness and flip reach the panel from ui_step on the next frame.
            offset_deci_f.store(s.offset_deci_f, std::memory_order_relaxed);
            return;
        }
        case core::menu::Action::Restart:
            ESP_LOGI(kTag, "restarting to apply settings");
            esp_restart();
        case core::menu::Action::FactoryReset:
            if (const esp_err_t error = storage::erase(); error != ESP_OK) {
                ESP_LOGE(kTag, "Factory reset failed: %s", esp_err_to_name(error));
                return;  // Restarting would only come back with the same settings.
            }
            ESP_LOGW(kTag, "factory reset, restarting");
            esp_restart();
    }
}

void ui_step() {
    static core::menu::Menu menu{boot_settings};  // Built on the first step, after start_tasks().
    static core::ui::IdleDimmer dimmer;
    static core::Framebuffer frame;
    static core::ui::Inputs in;
    static uint32_t last_render_ms = 0;
    static bool rendered = false;

    auto now_ms = static_cast<uint32_t>(esp_timer_get_time() / 1000);
    static core::KnobMotion knob_motion;
    const controls::Input input = controls::poll(now_ms);
    const core::menu::Mode mode_before = menu.mode();
    const core::menu::Item cursor_before = menu.cursor();
    const core::Settings draft_before = menu.draft();
    const bool action_before = menu.action_chosen();
    const uint8_t page_before = menu.diagnostics_page();
    // Whether the last frame that fully reached the panel showed Reset/Restart lit.
    static bool action_shown = false;
    // The press first, so it acts on what the screen showed; a knob change in the same poll
    // applies after it. A tap confirms Reset or Restart only if a complete frame showed it lit:
    // if the panel couldn't be updated, the tap is dropped and staff can tap again
    // (Codex review: a tap must never confirm a choice not yet drawn).
    if (input.press && *input.press == core::ButtonEvent::Short && menu.action_chosen() &&
        !action_shown) {
        ESP_LOGW(kTag, "tap ignored: the screen doesn't show the chosen action yet");
    } else if (input.press) {
        carry_out(menu.handle(*input.press, now_ms), menu);
    }
    bool knob_turned = false;
    if (input.knob) {
        menu.knob(*input.knob, now_ms);
        knob_turned = knob_motion.update(*input.knob);
    }
    menu.tick(now_ms);
    // Redraw at once when anything the menu shows changed, so turning the knob feels immediate
    // and the frame is on the panel before the next poll: a tap then never acts on a choice
    // (Keep/Reset, Later/Restart) that wasn't drawn yet (Codex review).
    const bool changed = input.press.has_value() || menu.mode() != mode_before ||
                         menu.cursor() != cursor_before || menu.draft() != draft_before ||
                         menu.action_chosen() != action_before ||
                         menu.diagnostics_page() != page_before || knob_turned;
    if (rendered && !changed && now_ms - last_render_ms < kRenderPeriodMs) {
        return;
    }

    core::ProbeState snapshot;
    // A lock timeout leaves a fault/stale snapshot so the UI shows a probe fault.
    (void)state::snapshot(snapshot);
    if (snapshot.thermal == core::ThermalLevel::Critical) {
        menu.close();  // The probe is about to sleep: drop any unsaved edit.
    }
    now_ms = static_cast<uint32_t>(esp_timer_get_time() / 1000);
    in.state = snapshot;
    in.now_ms = now_ms;
    in.ssid = net::ssid();
    in.password = net::kPassword;
    in.show_password = menu.settings().show_password;
    in.version = esp_app_get_description()->version;
    in.menu = &menu;
    in.address = net::kApIp;
    core::ui::render(in, frame);

    // Burn-in protection (#20): move the picture a pixel every few minutes, dim an idle screen.
    const core::ui::Screen screen = core::ui::choose_screen(in);
    if (core::ui::shifts(screen)) {
        const core::ui::Offset offset = core::ui::burn_in_offset(now_ms);
        core::ui::shift(frame, offset.dx, offset.dy);
    }
    // A warning on screen counts as activity, so the overheat banner or the power warning never
    // appears at the dimmed contrast.
    const bool activity = changed || controls::button_down() ||
                          snapshot.thermal != core::ThermalLevel::Normal || snapshot.power_warning;
    const bool dim = dimmer.update(screen, activity, now_ms);
    const core::Settings& settings = menu.settings();
    display::configure(dim ? 0 : settings.brightness, settings.display_flip);  // Sent on change.
    if (menu.action_chosen() && !action_before) {
        // Reset or Restart just lit up: resend the whole screen, so "shown" below means the
        // panel was set up, fully redrawn and switched on with it lit.
        display::refresh();
    }
    const bool shown = display::show(frame, now_ms);
    action_shown = shown && menu.action_chosen();
    last_render_ms = now_ms;
    rendered = true;
}

void health_init() {
    const esp_err_t error = health::init();
    if (error != ESP_OK) {
        ESP_LOGW(kTag, "Die sensor initialization failed: %s", esp_err_to_name(error));
    }
}

const char* thermal_level_name(core::ThermalLevel level) {
    switch (level) {
        case core::ThermalLevel::Normal:
            return "Normal";
        case core::ThermalLevel::Warn:
            return "Warn";
        case core::ThermalLevel::Critical:
            return "Critical";
    }
    return "unknown";
}

constexpr size_t kThermalReadingTextSize = 12;

const char* thermal_reading_text(std::optional<core::DeciC> reading,
                                 char (&text)[kThermalReadingTextSize]) {
    if (!reading) {
        return "unavailable";
    }
    const int32_t value = reading->v;
    const int32_t magnitude = value < 0 ? -value : value;
    std::snprintf(text, sizeof(text), "%s%ld.%ld C", value < 0 ? "-" : "",
                  static_cast<long>(magnitude / 10), static_cast<long>(magnitude % 10));
    return text;
}

void thermal_step(const core::ProbeState& snapshot) {
    static core::ThermalPolicy policy;
    const auto die = health::read_die();
    const auto ambient = snapshot.cold_junction;
    const auto level = policy.update(ambient, die);
    if (!state::update([=](core::ProbeState& s) {
            s.die = die;
            s.thermal = level;
        })) {
        // Retry publication next round so the UI can receive Critical before sleep.
        return;
    }

    if (level != snapshot.thermal) {
        char ambient_text[kThermalReadingTextSize];
        char die_text[kThermalReadingTextSize];
        const char* ambient_c = thermal_reading_text(ambient, ambient_text);
        const char* die_c = thermal_reading_text(die, die_text);
        const char* from = thermal_level_name(snapshot.thermal);
        const char* to = thermal_level_name(level);
        if (level > snapshot.thermal) {
            ESP_LOGW(kTag, "Thermal level %s -> %s, ambient %s, die %s", from, to, ambient_c, die_c);
        } else {
            ESP_LOGI(kTag, "Thermal level %s -> %s, ambient %s, die %s", from, to, ambient_c, die_c);
        }
    }
    if (level == core::ThermalLevel::Critical) {
        health::enter_protective_sleep();
    }
}

uint32_t smallest_stack_free();  // Defined after the task table.

// A task that stopped running its rounds without tripping the watchdog (e.g. never scheduled
// again) is a hang too: panic so it reboots and leaves a coredump (R3), shown as "Crash".
void check_liveness(uint32_t now_ms) {
    static core::StallDetector sensor;
    static core::StallDetector net;
    if (sensor.update(sensor_rounds.load(std::memory_order_relaxed), now_ms)) {
        esp_system_abort("sensor task stopped running for 10 s");
    }
    if (net.update(net_rounds.load(std::memory_order_relaxed), now_ms)) {
        esp_system_abort("net task stopped running for 10 s");
    }
}

// Memory margins for Diagnostics, every 10 s (the stack scan reads every task's stack).
void measure_memory(uint32_t now_ms) {
    constexpr uint32_t kPeriodMs = 10'000;
    static bool measured = false;
    static uint32_t last_ms = 0;
    if (measured && now_ms - last_ms < kPeriodMs) {
        return;
    }
    measured = true;
    last_ms = now_ms;
    const uint32_t heap = esp_get_minimum_free_heap_size();
    const uint32_t stack = smallest_stack_free();
    state::update([=](core::ProbeState& s) {
        s.min_free_heap = heap;
        s.min_stack_free = stack;
    });
}

// After kPowerCalmS without a dip the count clears (R2), so a single fluke at plug-in isn't
// still counted hours later; a warning that was on ends and full Wi-Fi power returns.
void end_power_warning_when_calm(const core::ProbeState& snapshot, uint32_t uptime_s) {
    if (uptime_s < core::kPowerCalmS || (!snapshot.power_warning && snapshot.brownouts == 0)) {
        return;
    }
    health::clear_brownouts();
    if (!snapshot.power_warning) {
        state::update([](core::ProbeState& s) { s.brownouts = 0; });
        return;
    }
    const int8_t tx = core::effective_tx_power_qdbm(boot_settings.tx_power_qdbm,
                                                    board::kBoard.wifi_max_tx_power_qdbm);
    (void)net::set_tx_power(tx);  // Logged by net on failure; the AP keeps working either way.
    state::update([](core::ProbeState& s) {
        s.power_warning = false;
        s.brownouts = 0;
    });
    ESP_LOGI(kTag, "no power dips for %lu min: power warning cleared, Wi-Fi power restored",
             static_cast<unsigned long>(core::kPowerCalmS / 60));
}

#if CONFIG_PROBE_FAULT_TEST_HANG || CONFIG_PROBE_FAULT_TEST_CRASH
// Fault-test builds only (#26, Kconfig PROBE_FAULT_TEST): fail on purpose 30 s after power-on,
// once. After the probe's own restart (reset cause Freeze or Crash) it runs normally, so the
// tester can read the reason on Diagnostics.
void fault_test(const core::ProbeState& snapshot, uint32_t uptime_s) {
    constexpr uint32_t kFaultAfterS = 30;
    const bool own_restart = snapshot.reset_cause == core::ResetCause::Watchdog ||
                             snapshot.reset_cause == core::ResetCause::Crash;
    if (own_restart || uptime_s < kFaultAfterS) {
        return;
    }
#if CONFIG_PROBE_FAULT_TEST_HANG
    ESP_LOGE(kTag, "FAULT TEST: health task freezing; the task watchdog should restart the probe");
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(1000));  // Yields, so only this task's watchdog feed stops.
    }
#else
    esp_system_abort("FAULT TEST: deliberate crash");
#endif
}
#endif

void health_step() {
    const int64_t now_us = esp_timer_get_time();
    const auto now_ms = static_cast<uint32_t>(now_us / 1000);
    check_liveness(now_ms);
    measure_memory(now_ms);
    core::ProbeState snapshot;
    if (!state::snapshot(snapshot)) {
        return;
    }
    end_power_warning_when_calm(snapshot, static_cast<uint32_t>(now_us / 1'000'000));
#if CONFIG_PROBE_FAULT_TEST_HANG || CONFIG_PROBE_FAULT_TEST_CRASH
    fault_test(snapshot, static_cast<uint32_t>(now_us / 1'000'000));
#endif
    thermal_step(snapshot);  // Last: Critical doesn't return (protective sleep).
}

struct Task {
    const char* name;
    UBaseType_t priority;
    uint32_t stack_bytes;
    uint32_t period_ms;
    void (*step)();
    StackType_t* stack;
    void (*init)() = nullptr;
    StaticTask_t storage{};
    TaskHandle_t handle{};
};

Task tasks[] = {
    // MAX6675 needs at least 220 ms between reads to finish a conversion.
    {"sensor", 5, kSensorStackBytes, 250, sensor_step, sensor_stack, sensor_init},
    // Polling select() with zero wait lets vTaskDelayUntil yield to the single-core idle task
    // and its watchdog between rounds. The 20 ms poll period adds at most 20 ms of polling
    // latency to Artisan's 1–3 s polling interval.
    {"net", 4, kNetStackBytes, 20, net_step, net_stack, net_init},
    {"ui", 3, kUiStackBytes, kUiPeriodMs, ui_step, ui_stack, ui_init},
    {"health", 2, kHealthStackBytes, 1000, health_step, health_stack, health_init},
};

void run_task(void* arg) {
    const auto& task = *static_cast<const Task*>(arg);

    // A hang in any of our tasks must cause a panic and reboot (reliability R3).
    const esp_err_t result = esp_task_wdt_add(nullptr);
    if (result != ESP_OK) {
        ESP_LOGE(kTag, "Unable to watch task %s: %s", task.name, esp_err_to_name(result));
        // Retry setup by rebooting because an unwatched task would violate R3.
        esp_restart();
    }
    ESP_LOGI(kTag, "task %s started", task.name);

    if (task.init != nullptr) {
        task.init();
    }
    const TickType_t period = pdMS_TO_TICKS(task.period_ms);
    TickType_t wake = xTaskGetTickCount();
    int64_t last_heartbeat_us = esp_timer_get_time();
    while (true) {
        task.step();
        const int64_t now = esp_timer_get_time();
        if (now - last_heartbeat_us >= kHeartbeatIntervalUs) {
            ESP_LOGD(kTag, "task %s heartbeat", task.name);
            last_heartbeat_us = now;
        }
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_task_wdt_reset());
        vTaskDelayUntil(&wake, period);
    }
}

}  // namespace

void start_tasks(const core::Settings& settings) {
    boot_settings = settings;
    offset_deci_f.store(settings.offset_deci_f, std::memory_order_relaxed);
    for (auto& task : tasks) {
        task.handle = xTaskCreateStatic(run_task, task.name, task.stack_bytes, &task, task.priority,
                                        task.stack, &task.storage);
        if (task.handle == nullptr) {
            ESP_LOGE(kTag, "Unable to create task %s", task.name);
            // The probe cannot finish setup with a missing task. Panic reboots it to retry.
            std::abort();
        }
    }
}

namespace {

uint32_t smallest_stack_free() {
    uint32_t smallest = UINT32_MAX;
    for (const auto& task : tasks) {
        if (task.handle != nullptr) {
            const uint32_t free_bytes = uxTaskGetStackHighWaterMark(task.handle);
            smallest = free_bytes < smallest ? free_bytes : smallest;
        }
    }
    return smallest == UINT32_MAX ? 0 : smallest;
}

}  // namespace

void log_stack_high_water() {
    for (const auto& task : tasks) {
        // ESP-IDF reports the minimum free stack in bytes.
        const auto free_bytes = uxTaskGetStackHighWaterMark(task.handle);
        ESP_LOGI(kTag, "task %s stack high-water mark: %u B free", task.name,
                 static_cast<unsigned>(free_bytes));
    }
}
