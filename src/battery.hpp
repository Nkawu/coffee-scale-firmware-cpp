#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_oneshot.h"

namespace scale {

class Battery {
public:
    bool initialize();
    void update(std::uint32_t now);
    void power_off();
    std::optional<int> estimate(std::uint32_t now) const;
    std::optional<int> last_estimate() const { return percent_; }
    int millivolts() const { return static_cast<int>(voltage_ + 0.5); }
    int raw_counts() const { return raw_counts_; }
    int adc_pin_mv() const { return adc_pin_mv_; }
    int sampled_cell_mv() const { return sampled_cell_mv_; }

private:
    adc_oneshot_unit_handle_t adc_ = nullptr;
    adc_cali_handle_t calibration_ = nullptr;
    std::array<int, 16> readings_{};
    std::optional<int> percent_;
    double voltage_ = 0;
    int raw_counts_ = 0;
    int adc_pin_mv_ = 0;
    int sampled_cell_mv_ = 0;
    bool enabled_ = false;
    bool sampled_ = false;
    int count_ = -1;
    std::uint32_t attempted_ms_ = 0;
    std::uint32_t next_read_ms_ = 0;
    std::uint32_t success_ms_ = 0;
};

} // namespace scale
