#include "battery.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "driver/gpio.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"

#include "scale/board.hpp"

namespace scale {
namespace {
constexpr auto enable = static_cast<gpio_num_t>(board::battery_enable);
static_assert(board::battery_adc == 35, "Update ADC1 mapping if the board changes");
constexpr adc_channel_t channel = ADC_CHANNEL_7;

double fallback_cell_mv(double raw) {
    // Public-domain EzSBC polynomial adapted in the MicroPython firmware.
    return 2000 * ((((-1.6e-14 * raw + 1.18171e-10) * raw - 3.01211691e-7)
                   * raw + 0.001109019271794) * raw + 0.034143524634089);
}

int estimate_percent(double mv) {
    constexpr int curve[] = {0, 6, 15, 33, 50, 59, 72, 83, 94, 100};
    if (mv <= 3300) {
        return 0;
    }
    if (mv >= 4200) {
        return 100;
    }
    const double position = (mv - 3300) / 100;
    const auto floor = static_cast<int>(position);
    return static_cast<int>(curve[floor] + (position - floor) *
                            (curve[floor + 1] - curve[floor]) + 0.5);
}
}

bool Battery::initialize() {
    gpio_config_t sense{};
    sense.pin_bit_mask = 1ULL << enable;
    sense.mode = GPIO_MODE_OUTPUT;
    if (gpio_set_level(enable, 0) != ESP_OK || gpio_config(&sense) != ESP_OK) {
        return false;
    }
    adc_oneshot_unit_init_cfg_t unit{};
    unit.unit_id = ADC_UNIT_1;
    if (adc_oneshot_new_unit(&unit, &adc_) != ESP_OK) {
        return false;
    }
    adc_oneshot_chan_cfg_t config{};
    config.atten = ADC_ATTEN_DB_12;
    config.bitwidth = ADC_BITWIDTH_12;
    if (adc_oneshot_config_channel(adc_, channel, &config) != ESP_OK) {
        adc_oneshot_del_unit(adc_);
        adc_ = nullptr;
        return false;
    }

    adc_cali_line_fitting_efuse_val_t efuse{};
    if (adc_cali_scheme_line_fitting_check_efuse(&efuse) == ESP_OK &&
        efuse != ADC_CALI_LINE_FITTING_EFUSE_VAL_DEFAULT_VREF) {
        adc_cali_line_fitting_config_t calibration{};
        calibration.unit_id = unit.unit_id;
        calibration.atten = config.atten;
        calibration.bitwidth = config.bitwidth;
        if (adc_cali_create_scheme_line_fitting(&calibration, &calibration_) != ESP_OK) {
            calibration_ = nullptr;
        }
    }
    ESP_LOGI("scale-battery", "ADC voltage source %s", calibration_ ? "eFuse line calibration" : "EzSBC fallback");
    return true;
}

void Battery::power_off() {
    gpio_set_level(enable, 0);
    enabled_ = false;
}

std::optional<int> Battery::estimate(std::uint32_t now) const {
    return now - success_ms_ < 120000 ? percent_ : std::nullopt;
}

void Battery::update(std::uint32_t now) {
    if (!adc_) {
        return;
    }
    if (!enabled_) {
        if (sampled_ && now - attempted_ms_ < 30000) {
            return;
        }
        sampled_ = true;
        attempted_ms_ = now;
        if (gpio_set_level(enable, 1) != ESP_OK) {
            return;
        }
        enabled_ = true;
        count_ = -1; // discard the first conversion
        next_read_ms_ = now + 10;
        return;
    }
    if (static_cast<std::int32_t>(now - next_read_ms_) < 0) {
        return;
    }
    int raw;
    if (adc_oneshot_read(adc_, channel, &raw) != ESP_OK || raw < 0 || raw > 4095) {
        power_off();
        return;
    }
    if (count_ >= 0) {
        readings_[count_] = raw;
    }
    next_read_ms_ = now + 1;
    if (++count_ != static_cast<int>(readings_.size())) {
        return;
    }
    power_off();
    std::sort(readings_.begin(), readings_.end());
    const double average = std::accumulate(readings_.begin() + 2, readings_.end() - 2, 0) / 12.0;
    const auto raw_counts = static_cast<int>(average + 0.5);
    int adc_mv = 0;
    const bool calibrated = calibration_ && adc_cali_raw_to_voltage(calibration_, raw_counts, &adc_mv) == ESP_OK;
    const double mv = calibrated ? 2.0 * adc_mv : fallback_cell_mv(average);
    if (mv < 2500 || mv > 4500) {
        return;
    }
    raw_counts_ = raw_counts;
    adc_pin_mv_ = calibrated ? adc_mv : static_cast<int>(mv / 2 + 0.5);
    sampled_cell_mv_ = static_cast<int>(mv + 0.5);
    voltage_ = !percent_ || mv <= 3500 ? mv : voltage_ + 0.25 * (mv - voltage_);
    const int percent = estimate_percent(voltage_);
    if (!percent_ || percent == 0 || percent == 100 || std::abs(percent - *percent_) >= 2) {
        percent_ = percent;
    }
    success_ms_ = now;
}

} // namespace scale
