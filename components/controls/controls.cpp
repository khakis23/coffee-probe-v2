#include "controls/controls.hpp"

#include "board/board.hpp"
#include "core/knob.hpp"
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"

namespace controls {
namespace {

constexpr const char* kTag = "controls";
// Read failures are logged at most this often, so a broken ADC doesn't flood the log.
constexpr uint32_t kErrorLogPeriodMs = 10'000;
// A knob whose ADC setup failed is set up again this often (Codex review: one failure at boot
// must not leave the menu without a knob until the next restart).
constexpr uint32_t kKnobRetryMs = 5'000;

constexpr gpio_num_t kButton = board::kBoard.pins.button;
constexpr gpio_num_t kKnob = board::kBoard.pins.knob_adc;

// The UI task is the only caller of poll(); init() runs before it starts (app_main, then the
// UI task's own init), never at the same time.
core::Debouncer debouncer;
// A button already down when polling starts (still held after the power-on factory reset) is
// ignored until it has been seen released, so it can't open the menu by itself.
bool armed = false;
bool button_ready = false;

adc_oneshot_unit_handle_t adc = nullptr;
adc_channel_t knob_channel{};
core::KnobFilter knob_filter;
uint32_t last_error_log_ms = 0;
bool error_logged = false;
uint32_t last_knob_retry_ms = 0;

esp_err_t init_button() {
    if (button_ready || kButton == GPIO_NUM_NC) {
        return ESP_OK;
    }
    gpio_config_t config{};
    config.pin_bit_mask = 1ULL << kButton;
    config.mode = GPIO_MODE_INPUT;
    config.pull_up_en = GPIO_PULLUP_ENABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    const esp_err_t error = gpio_config(&config);
    button_ready = error == ESP_OK;
    return error;
}

esp_err_t init_knob() {
    if (adc != nullptr || kKnob == GPIO_NUM_NC) {
        return ESP_OK;
    }
    adc_unit_t unit{};
    esp_err_t error = adc_oneshot_io_to_channel(kKnob, &unit, &knob_channel);
    if (error != ESP_OK) {
        return error;
    }
    adc_oneshot_unit_init_cfg_t unit_config{};
    unit_config.unit_id = unit;
    unit_config.ulp_mode = ADC_ULP_MODE_DISABLE;
    // The driver allocates its unit context once, here at init; never again at runtime.
    error = adc_oneshot_new_unit(&unit_config, &adc);
    if (error != ESP_OK) {
        adc = nullptr;
        return error;
    }
    adc_oneshot_chan_cfg_t channel_config{};
    // 12 dB: the widest input range, so most of the knob's 0..3.3 V travel is measurable.
    channel_config.atten = ADC_ATTEN_DB_12;
    channel_config.bitwidth = ADC_BITWIDTH_12;
    error = adc_oneshot_config_channel(adc, knob_channel, &channel_config);
    if (error != ESP_OK) {
        (void)adc_oneshot_del_unit(adc);
        adc = nullptr;
    }
    return error;
}

std::optional<uint16_t> read_knob(uint32_t now_ms) {
    if (adc == nullptr) {
        if (kKnob == GPIO_NUM_NC || now_ms - last_knob_retry_ms < kKnobRetryMs) {
            return std::nullopt;
        }
        last_knob_retry_ms = now_ms;
        if (const esp_err_t error = init_knob(); error != ESP_OK) {
            ESP_LOGD(kTag, "Knob setup retry failed: %s", esp_err_to_name(error));
            return std::nullopt;
        }
        ESP_LOGI(kTag, "Knob set up on retry");
    }
    int raw = 0;
    const esp_err_t error = adc_oneshot_read(adc, knob_channel, &raw);
    if (error != ESP_OK) {
        if (!error_logged || now_ms - last_error_log_ms >= kErrorLogPeriodMs) {
            ESP_LOGW(kTag, "Knob read failed: %s", esp_err_to_name(error));
            last_error_log_ms = now_ms;
            error_logged = true;
        }
        return std::nullopt;
    }
    return knob_filter.update(static_cast<uint16_t>(raw < 0 ? 0 : raw));
}

}  // namespace

esp_err_t init() {
    const esp_err_t button_error = init_button();
    if (button_error != ESP_OK) {
        ESP_LOGW(kTag, "Button setup failed: %s", esp_err_to_name(button_error));
    }
    const esp_err_t knob_error = init_knob();
    if (knob_error != ESP_OK) {
        ESP_LOGW(kTag, "Knob setup failed: %s", esp_err_to_name(knob_error));
    }
    return button_error != ESP_OK ? button_error : knob_error;
}

Input poll(uint32_t now_ms) {
    Input input;
    const bool pressed = button_raw_down();
    armed = armed || !pressed;
    input.press = debouncer.update(armed && pressed, now_ms);
    input.knob = read_knob(now_ms);
    return input;
}

bool button_down() { return debouncer.pressed(); }

// GPIO_NUM_NC or a pin that failed setup never reports a press.
bool button_raw_down() { return button_ready && gpio_get_level(kButton) == 0; }

}  // namespace controls
