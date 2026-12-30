#include <algorithm>
#include <cstdint>
#include <optional>

#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "battery.hpp"
#include "ble.hpp"
#include "display.hpp"
#include "scale/board.hpp"
#include "scale/button.hpp"
#include "scale/calibration.hpp"
#include "scale/measurement.hpp"
#include "scale/notification.hpp"
#include "scale/startup_stability.hpp"

namespace {
using namespace scale;
constexpr auto clock_pin = static_cast<gpio_num_t>(board::hx711_clock);
constexpr auto data_pin = static_cast<gpio_num_t>(board::hx711_data);
constexpr auto tare_pin = static_cast<gpio_num_t>(board::tare_wake);
constexpr auto sleep_pin = static_cast<gpio_num_t>(board::sleep);
constexpr char tag[] = "coffee-scale";
constexpr unsigned hx_timeout_ms = 1000;
constexpr unsigned recovery_ms = 2000;
static_assert(board::hx711_gain == 64, "The HX711 frame sends three gain pulses");

std::uint32_t milliseconds() {
    return static_cast<std::uint32_t>(esp_timer_get_time() / 1000);
}

struct TimingStats {
    unsigned frames = 0;
    unsigned notifications = 0;
#ifdef SCALE_DECENT
    unsigned decent_notifications = 0;
#endif
    unsigned min_gap_ms = 0;
    unsigned max_gap_ms = 0;
    unsigned max_flush_us = 0;
    std::uint32_t last_notify_ms = 0;

    void notified(std::uint32_t now) {
        if (notifications != 0) {
            const unsigned gap = now - last_notify_ms;
            if (notifications == 1 || gap < min_gap_ms) {
                min_gap_ms = gap;
            }
            max_gap_ms = std::max(max_gap_ms, gap);
        }
        ++notifications;
        last_notify_ms = now;
    }
};

bool configure_pin(gpio_num_t pin, gpio_mode_t mode, bool pull_up = false, bool pull_down = false) {
    gpio_config_t config{};
    config.pin_bit_mask = 1ULL << pin;
    config.mode = mode;
    config.pull_up_en = pull_up ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE;
    config.pull_down_en = pull_down ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE;
    return gpio_config(&config) == ESP_OK;
}

// One NVS key keeps the saved factor independent of the volatile tare offset.
constexpr char calibration_namespace[] = "scale";
constexpr char calibration_key[] = "counts_per_g";
constexpr double factor_resolution = 1000.0;

double load_calibration() {
    nvs_handle_t handle;
    if (nvs_open(calibration_namespace, NVS_READONLY, &handle) != ESP_OK) {
        return board::counts_per_gram;
    }
    std::uint32_t stored = 0;
    const auto result = nvs_get_u32(handle, calibration_key, &stored);
    nvs_close(handle);
    const double factor = stored / factor_resolution;
    return result == ESP_OK && valid_calibration_factor(factor) ? factor : board::counts_per_gram;
}

bool save_calibration(double factor) {
    nvs_handle_t handle;
    auto result = nvs_open(calibration_namespace, NVS_READWRITE, &handle);
    if (result == ESP_OK) {
        result = nvs_set_u32(handle, calibration_key, static_cast<std::uint32_t>(factor * factor_resolution + 0.5));
        if (result == ESP_OK) {
            result = nvs_commit(handle);
        }
        nvs_close(handle);
    }
    if (result != ESP_OK) {
        ESP_LOGW(tag, "Calibration save failed: %s", esp_err_to_name(result));
    }
    return result == ESP_OK;
}

class LoadCell {
public:
    explicit LoadCell(double factor) : factor_(factor) {}

    void initialize(std::uint32_t now) {
        gpio_set_level(clock_pin, 0);
        ready_ms_ = now;
        recovering_ = !configure_pin(clock_pin, GPIO_MODE_OUTPUT) ||
                      gpio_hold_dis(clock_pin) != ESP_OK ||
                      !configure_pin(data_pin, GPIO_MODE_INPUT, true);
        settling_ = 4;
        startup_gate_.reset();
        filter_ = WeightFilter{};
        live_ = false;
    }

    void request_tare() {
        manual_tare_ = true;
        pending_tare_ = 3;
        clear_partial_tare();
        stable_since_.reset();
    }

    std::optional<std::int32_t> update(std::uint32_t now, bool calibrating) {
        if (recovering_) {
            if (now - ready_ms_ < recovery_ms) {
                return std::nullopt;
            }
            initialize(now);
            if (recovering_) {
                return std::nullopt;
            }
        }

        if (gpio_get_level(data_pin)) {
            if (now - ready_ms_ >= hx_timeout_ms) {
                ESP_LOGW(tag, "HX711 not ready, will retry");
                recovering_ = true;
                live_ = false;
                ready_ms_ = now;
                publishable_ = std::nullopt;
                stable_since_.reset();
                clear_partial_tare();
                if (!manual_tare_) {
                    pending_tare_ = 0;
                }
                gpio_set_level(clock_pin, 1);
            }
            return std::nullopt;
        }

        ready_ms_ = now;
        last_raw_ = read_frame();
        if (settling_ != 0) {
            --settling_;
            if (settling_ == 0 && !offset_ && !manual_tare_ && !startup_tare_blocked_) {
                startup_gate_.emplace(now);
            }
            return std::nullopt;
        }
        live_ = true;
        if (calibrating) {
            publishable_.reset();
            return last_raw_;
        }

        // A clipped ADC frame must never take the large-step fast path or
        // contribute to a tare. Calibration checks its own raw frames.
        if (saturated_sample(last_raw_)) {
            live_ = false;
            publishable_.reset();
            stable_since_.reset();
            clear_partial_tare();
            filter_ = WeightFilter{};
            return std::nullopt;
        }

        if (!offset_ && !manual_tare_ && pending_tare_ == 0) {
            if (startup_tare_blocked_) {
                return last_raw_;
            }
            const auto state = startup_gate_->observe(last_raw_ / factor_, now);
            if (state == StartupState::timed_out) {
                startup_tare_blocked_ = true;
                ESP_LOGW(tag, "Startup did not stabilize. Clear platform and press tare.");
            }
            if (state != StartupState::stable) {
                return last_raw_;
            }
            pending_tare_ = 15;
        }

        if (pending_tare_) {
            tare_sum_ += last_raw_;
            if (++tare_count_ < pending_tare_) {
                return last_raw_;
            }
            offset_ = static_cast<double>(tare_sum_) / tare_count_;
            clear_partial_tare();
            pending_tare_ = 0;
            manual_tare_ = false;
            startup_tare_blocked_ = false;
            filter_.reset(0, now);
            stable_since_.reset();
            publishable_ = 0;
            ESP_LOGI(tag, "HX711 tare done, offset=%.1f counts", *offset_);
            return last_raw_;
        }

        const double raw_grams = (last_raw_ - *offset_) / factor_;
        const double filtered = filter_.update(raw_grams, now);
        publishable_ = round_weight(filtered);
        update_stability(raw_grams, now);
        return last_raw_;
    }

    void apply_calibration(double factor, double zero, std::uint32_t now) {
        factor_ = factor;
        offset_ = zero;
        filter_.reset(live_raw(now) ? (last_raw_ - zero) / factor_ : 0, now);
        publishable_.reset();
        stable_since_.reset();
    }

    bool startup_tare_blocked() const { return startup_tare_blocked_ && !manual_tare_; }
    bool weighing() const { return publishable_ && pending_tare_ == 0; }
    std::optional<std::int32_t> live_raw(std::uint32_t now) const {
        return live_ && now - ready_ms_ <= 500 ? std::optional{last_raw_} : std::nullopt;
    }
    std::optional<std::int32_t> weight() const { return publishable_; }
    std::int32_t raw() const { return last_raw_; }

    bool stable(std::uint32_t now) const {
        return stable_since_ && now - last_ms_ <= 500 && now - *stable_since_ >= 1000;
    }

    const char* status() const {
        if (recovering_) {
            return "SENSOR ERROR";
        }
        if (startup_tare_blocked_) {
            return "PRESS TARE";
        }
        if (offset_) {
            return "OUT OF RANGE";
        }
        return "WAIT";
    }

private:
    static std::int32_t read_frame() {
        static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
        std::uint32_t bits = 0;
        // A prolonged HIGH pulse powers down the HX711. Protect the entire
        // 24-bit transfer and three gain pulses from ISR preemption.
        portENTER_CRITICAL(&mux);
        for (int bit = 0; bit < 27; ++bit) {
            gpio_set_level(clock_pin, 1);
            esp_rom_delay_us(1);
            if (bit < 24) {
                bits = (bits << 1) | gpio_get_level(data_pin);
            }
            gpio_set_level(clock_pin, 0);
            esp_rom_delay_us(1);
        }
        portEXIT_CRITICAL(&mux);
        return signed_sample(bits);
    }

    void clear_partial_tare() {
        tare_sum_ = 0;
        tare_count_ = 0;
    }

    void update_stability(double grams, std::uint32_t now) {
        if (!stable_since_ || now - last_ms_ > 500) {
            stable_since_ = now;
            low_ = high_ = grams;
        } else {
            low_ = std::min(low_, grams);
            high_ = std::max(high_, grams);
            if (high_ - low_ > 0.100001) {
                stable_since_ = now;
                low_ = high_ = grams;
            }
        }
        last_ms_ = now;
    }

    WeightFilter filter_;
    std::optional<StartupStability> startup_gate_;
    std::optional<double> offset_;
    std::optional<std::int32_t> publishable_;
    std::optional<std::uint32_t> stable_since_;
    std::uint32_t ready_ms_ = 0;
    std::uint32_t last_ms_ = 0;
    std::int64_t tare_sum_ = 0;
    std::int32_t last_raw_ = 0;
    unsigned settling_ = 0;
    unsigned pending_tare_ = 0;
    unsigned tare_count_ = 0;
    bool recovering_ = false;
    bool manual_tare_ = false;
    bool startup_tare_blocked_ = false;
    bool live_ = false;
    double factor_;
    double low_ = 0;
    double high_ = 0;
};

void sleep_scale(Display& display, Battery& battery) {
    if (gpio_get_level(tare_pin)) {
        ESP_LOGW(tag, "Release the wake button before sleeping");
        return;
    }
    if (rtc_gpio_pullup_dis(tare_pin) != ESP_OK || rtc_gpio_pulldown_en(tare_pin) != ESP_OK ||
        esp_sleep_enable_ext0_wakeup(tare_pin, 1) != ESP_OK) {
        ESP_LOGE(tag, "Could not configure right-button wake");
        return;
    }
    if (gpio_set_level(clock_pin, 1) != ESP_OK || gpio_hold_en(clock_pin) != ESP_OK) {
        gpio_hold_dis(clock_pin);
        gpio_set_level(clock_pin, 0);
        ESP_LOGE(tag, "Could not hold HX711 PD_SCK high");
        return;
    }
    esp_rom_delay_us(1000);
    battery.power_off();
    display.power_off();
    ble::quiesce();
    ESP_LOGI(tag, "Entering deep sleep");
    esp_deep_sleep_start();
}

} // namespace

extern "C" void app_main() {
    static Display display;
    static Battery battery;
    static std::optional<Calibration> calibration;
    ESP_LOGI(tag, "C++ scale start, wake cause=%d", static_cast<int>(esp_sleep_get_wakeup_cause()));
    rtc_gpio_deinit(tare_pin);
    if (!configure_pin(tare_pin, GPIO_MODE_INPUT, false, true) ||
        !configure_pin(sleep_pin, GPIO_MODE_INPUT, false, true)) {
        ESP_LOGE(tag, "Button GPIO configuration failed");
    }
    if (!battery.initialize()) {
        ESP_LOGW(tag, "Battery ADC initialization failed");
    }
    const auto nvs_result = nvs_flash_init();
    if (nvs_result != ESP_OK) {
        ESP_LOGW(tag, "NVS initialization failed: %s", esp_err_to_name(nvs_result));
    }
    if (nvs_result != ESP_OK || !ble::initialize()) {
        ESP_LOGW(tag, "BLE initialization failed");
    }
    bool display_ready = display.initialize();
    auto last_oled = milliseconds();
    auto logo_since = last_oled;
    auto last_ble = last_oled;
    auto last_diag = last_oled;
    NotificationPacer notifications;
    TimingStats timing;
    bool logo = display_ready;
    Button tare{gpio_get_level(tare_pin) != 0, last_oled, 2000};
    Button sleep{gpio_get_level(sleep_pin) != 0, last_oled, 1000};
    const auto factor = load_calibration();
    ESP_LOGI(tag, "Calibration factor %.3f counts/g", factor);
    LoadCell sensor{factor};
    sensor.initialize(last_oled);
    bool diagnostics = false;
    bool save_prompt_visible = false;

    for (;;) {
        const auto now = milliseconds();
        const auto right = tare.update(gpio_get_level(tare_pin) != 0, now);
        const auto left = sleep.update(gpio_get_level(sleep_pin) != 0, now);
#ifdef SCALE_DECENT
        const auto taps = decent::weighing_taps(left, right, sensor.weighing(), calibration.has_value());
#endif
        if (left == Gesture::hold) {
            sleep_scale(display, battery);
        } else if (left == Gesture::tap && calibration) {
            calibration.reset();
        } else if (right == Gesture::hold && display_ready && !logo) {
            if (calibration) {
                if (calibration->status() != CalibrationStatus::sampling) {
                    diagnostics = !diagnostics;
                    save_prompt_visible = false;
                }
            } else if (sensor.weighing()) {
                calibration.emplace();
                diagnostics = false;
                save_prompt_visible = false;
                ble::quiesce();
            }
        } else if (right == Gesture::tap) {
            if (!calibration) {
#ifdef SCALE_DECENT
                // Startup recovery has no valid weight or brewing event.
                if (sensor.startup_tare_blocked()) sensor.request_tare();
#else
                sensor.request_tare();
#endif
            } else if (diagnostics) {
                diagnostics = false;
            } else if (calibration->step() == CalibrationStep::confirm && save_prompt_visible) {
                const auto new_factor = calibration->factor();
                if (save_calibration(new_factor)) {
                    sensor.apply_calibration(new_factor, calibration->zero(), now);
                    ESP_LOGI(tag, "Saved calibration %.3f counts/g", new_factor);
                    calibration.reset();
                } else {
                    calibration->save_failed();
                }
            } else {
                calibration->capture(now);
            }
        }
        const bool was_valid = sensor.weight().has_value();
        const auto sample = sensor.update(now, calibration.has_value());
        if (sample) {
            ++timing.frames;
        }
        if (calibration) {
            calibration->update(sample, now);
        }
        battery.update(now);
        const auto weight = sensor.weight();
        const auto ble_now = milliseconds();
        decent::View view;
#ifdef SCALE_DECENT
        if (!calibration) {
            const auto update = ble::update_decent(ble_now, sensor.weighing() ? weight : std::nullopt,
                                                   sensor.stable(now), sample.has_value(),
                                                   battery.estimate(now), taps);
            view = update.view;
            if (update.send_weight) ++timing.decent_notifications;
            if (update.tare) {
                ESP_LOGI(tag, "Decent tare requested");
                sensor.request_tare();
            }
        }
#endif
        const bool notify = notifications.due(ble_now, !calibration && sensor.weighing(), sample.has_value());
        // Continue servicing advertising, battery reads and faults during
        // gaps between frames, without re-notifying the previous reading.
        if (!calibration && (notify || ble_now - last_ble >= 100 || (was_valid && !weight))) {
            last_ble = ble_now;
            if (ble::service(weight, battery.last_estimate(), notify)) {
                timing.notified(milliseconds());
            }
        }
        if (!display_ready && now - last_oled >= 5000) {
            display_ready = display.initialize();
            last_oled = logo_since = milliseconds();
            logo = display_ready;
        } else if (display_ready && now - last_oled >= 100 && (!logo || now - logo_since >= 2000)) {
            logo = false;
            last_oled = now;
            if (!calibration) {
                display.draw_reading(weight, sensor.status(), ble::status(), sensor.stable(now),
                                     battery.estimate(now), battery.millivolts(), view);
            } else if (diagnostics) {
                display.draw_battery_diagnostics(battery.estimate(now).has_value(), battery.raw_counts(),
                                                 battery.adc_pin_mv(), battery.sampled_cell_mv());
            } else {
                display.draw_calibration(*calibration, sensor.live_raw(now));
            }
            const auto flush_start = esp_timer_get_time();
            display_ready = display.flush();
            const auto flush_us = static_cast<unsigned>(esp_timer_get_time() - flush_start);
            timing.max_flush_us = std::max(timing.max_flush_us, flush_us);
            save_prompt_visible = display_ready && calibration && !diagnostics &&
                                  calibration->step() == CalibrationStep::confirm;
            if (!display_ready && calibration) {
                calibration.reset();
                ESP_LOGW(tag, "Calibration cancelled after OLED fault");
            }
        }
        if (now - last_diag >= 5000) {
            ESP_LOGI(tag, "window_ms=%u hx_frames=%u notify_requests=%u gap_ms=%u..%u oled_max_us=%u",
                     static_cast<unsigned>(now - last_diag), timing.frames, timing.notifications,
                     timing.min_gap_ms, timing.max_gap_ms, timing.max_flush_us);
#ifdef SCALE_DECENT
            ESP_LOGI(tag, "decent_weight_queued=%u", timing.decent_notifications);
#endif
            timing = {};
            last_diag = now;
            ESP_LOGI(tag, "weight_valid=%d weight_cg=%ld raw=%ld battery=%d adc_raw=%d adc_mv=%d cell_mv=%d display=%d link=%d",
                     weight.has_value(), static_cast<long>(weight.value_or(0)),
                     static_cast<long>(sensor.raw()), battery.estimate(now).value_or(-1),
                     battery.raw_counts(), battery.adc_pin_mv(), battery.millivolts(),
                     display_ready, ble::connected());
        }
        vTaskDelay(1);
    }
}
