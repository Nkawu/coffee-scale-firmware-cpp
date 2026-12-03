#include "scale/calibration.hpp"

#include <cmath>
#include <limits>

namespace scale {

void Calibration::capture(std::uint32_t now) {
    if (!sample_ && step_ != CalibrationStep::confirm) {
        sample_.emplace(now);
        status_ = CalibrationStatus::sampling;
    }
}

void Calibration::update(std::optional<std::int32_t> raw, std::uint32_t now) {
    if (!sample_) {
        return;
    }
    auto state = sample_->status(now);
    if (raw) {
        const bool saturated = *raw == -8388608 || *raw == 8388607;
        const double grams = saturated ? std::numeric_limits<double>::quiet_NaN()
                                       : *raw / board::counts_per_gram;
        state = sample_->observe(grams, now);
    }
    if (state == StartupState::timed_out) {
        sample_.reset();
        status_ = CalibrationStatus::unstable;
    } else if (const auto mean = sample_->average()) {
        sample_.reset();
        accept_sample(*mean * board::counts_per_gram);
    }
}

void Calibration::accept_sample(double raw) {
    status_ = CalibrationStatus::ready;
    switch (step_) {
    case CalibrationStep::empty:
        initial_zero_ = raw;
        step_ = CalibrationStep::reference;
        break;
    case CalibrationStep::reference:
        factor_ = (raw - initial_zero_) / reference_grams;
        if (!valid_calibration_factor(factor_)) {
            status_ = CalibrationStatus::wrong_load;
            return;
        }
        step_ = CalibrationStep::repeat_empty;
        break;
    case CalibrationStep::repeat_empty:
        if (std::abs((raw - initial_zero_) / factor_) > verification_tolerance_grams) {
            status_ = CalibrationStatus::zero_shift;
            return;
        }
        repeat_zero_ = raw;
        step_ = CalibrationStep::repeat_reference;
        break;
    case CalibrationStep::repeat_reference:
        measured_grams_ = (raw - repeat_zero_) / factor_;
        if (std::abs(measured_grams_ - reference_grams) > verification_tolerance_grams) {
            status_ = CalibrationStatus::repeat_failed;
            step_ = CalibrationStep::repeat_empty;
            return;
        }
        step_ = CalibrationStep::confirm;
        break;
    case CalibrationStep::confirm:
        break;
    }
}

} // namespace scale
