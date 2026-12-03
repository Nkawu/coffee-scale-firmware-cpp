#pragma once

#include <cstdint>
#include <optional>

#include "scale/board.hpp"
#include "scale/startup_stability.hpp"

namespace scale {

inline constexpr double reference_grams = 100.0;
inline constexpr double verification_tolerance_grams = 0.25;

constexpr bool valid_calibration_factor(double counts_per_gram) {
    return counts_per_gram >= 0.8 * board::counts_per_gram &&
           counts_per_gram <= 1.2 * board::counts_per_gram;
}

enum class CalibrationStep { empty, reference, repeat_empty, repeat_reference, confirm };
enum class CalibrationStatus { ready, sampling, unstable, wrong_load, zero_shift, repeat_failed, save_failed };

class Calibration {
public:
    void capture(std::uint32_t now);
    void update(std::optional<std::int32_t> raw, std::uint32_t now);
    void save_failed() { status_ = CalibrationStatus::save_failed; }
    CalibrationStep step() const { return step_; }
    CalibrationStatus status() const { return status_; }
    double factor() const { return factor_; }
    double zero() const { return repeat_zero_; }
    double measured_grams() const { return measured_grams_; }

private:
    void accept_sample(double raw);

    std::optional<StartupStability> sample_;
    CalibrationStep step_ = CalibrationStep::empty;
    CalibrationStatus status_ = CalibrationStatus::ready;
    double initial_zero_ = 0;
    double repeat_zero_ = 0;
    double factor_ = 0;
    double measured_grams_ = 0;
};

} // namespace scale
