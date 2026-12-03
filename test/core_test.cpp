#include <cassert>
#include <cmath>
#include <cstdint>
#include <limits>

#include "scale/protocol.hpp"
#include "scale/button.hpp"
#include "scale/calibration.hpp"
#include "scale/measurement.hpp"
#include "scale/startup_stability.hpp"

using scale::StartupStability;
using scale::StartupState;
using scale::protocol::encode_weight;
using scale::protocol::WeightPayload;

void capture_stable(scale::Calibration& calibration, std::int32_t raw, std::uint32_t now) {
    calibration.capture(now);
    for (std::uint32_t elapsed = 0; elapsed <= 900; elapsed += 100) {
        calibration.update(raw, now + elapsed);
    }
}

int main() {
    assert(scale::signed_sample(0x7fffff) == 8388607);
    assert(scale::signed_sample(0x800000) == -8388608);
    assert(scale::signed_sample(0xffffff) == -1);
    assert(scale::round_weight(693.0) == 69300);
    assert(scale::round_weight(-693.0) == -69300);
    assert(scale::round_weight(0.125) == 10);
    assert(scale::round_weight(-0.125) == -10);
    assert(!scale::round_weight(21474836.50));
    assert(!scale::round_weight(std::numeric_limits<double>::max()));
    assert(!scale::round_weight(std::numeric_limits<double>::quiet_NaN()));

    scale::WeightFilter filter;
    const auto first = filter.update(100);
    assert(first == 50);
    for (int i = 0; i < 100; ++i) {
        filter.update(100);
    }
    filter.reset();
    assert(filter.update(100) == first);

    assert(encode_weight(0) == (WeightPayload{0, 0, 0, 0}));
    assert(encode_weight(69300) == (WeightPayload{0x00, 0x01, 0x0e, 0xb4}));
    assert(encode_weight(-69300) == (WeightPayload{0xff, 0xfe, 0xf1, 0x4c}));
    assert(encode_weight(std::numeric_limits<std::int32_t>::min()) ==
           (WeightPayload{0x80, 0, 0, 0}));
    assert(encode_weight(std::numeric_limits<std::int32_t>::max()) ==
           (WeightPayload{0x7f, 0xff, 0xff, 0xff}));

    StartupStability noisy{0};
    for (std::uint32_t now = 0; now < 5000; now += 100) {
        assert(noisy.observe(static_cast<double>(now) / 1000, now) == StartupState::waiting);
    }
    assert(noisy.status(5000) == StartupState::timed_out);
    assert(noisy.observe(0, 5000) == StartupState::timed_out);

    StartupStability missing{0};
    assert(missing.status(4999) == StartupState::waiting);
    assert(missing.status(5000) == StartupState::timed_out);

    constexpr std::uint32_t start = std::numeric_limits<std::uint32_t>::max() - 500;
    StartupStability steady{start};
    for (std::uint32_t elapsed = 0; elapsed < 1000; elapsed += 10) {
        const auto state = steady.observe(elapsed % 200 == 0 ? 0.05 : 0.0, start + elapsed);
        assert(state == (elapsed >= 900 ? StartupState::stable : StartupState::waiting));
    }
    assert(steady.status(start + 6000) == StartupState::stable);

    StartupStability interrupted{0};
    for (std::uint32_t now = 0; now <= 800; now += 100) {
        assert(interrupted.observe(0, now) == StartupState::waiting);
    }
    assert(interrupted.observe(0, 1500) == StartupState::waiting);
    assert(interrupted.observe(std::numeric_limits<double>::quiet_NaN(), 1600) ==
           StartupState::waiting);
    for (std::uint32_t now = 1700; now < 2600; now += 100) {
        assert(interrupted.observe(0, now) == StartupState::waiting);
    }
    assert(interrupted.observe(0, 2600) == StartupState::stable);

    using scale::Gesture;
    scale::Button right{true, 0, 2000};
    assert(right.update(true, 2500) == Gesture::none); // The wake press is still held.
    assert(right.update(false, 2510) == Gesture::none);
    assert(right.update(false, 2540) == Gesture::none);
    assert(right.update(true, 2600) == Gesture::none);
    assert(right.update(true, 2630) == Gesture::none);
    assert(right.update(false, 2700) == Gesture::none);
    assert(right.update(false, 2730) == Gesture::tap);
    assert(right.update(true, 2800) == Gesture::none);
    assert(right.update(true, 4799) == Gesture::none);
    assert(right.update(true, 4800) == Gesture::hold);
    assert(right.update(true, 4900) == Gesture::none);
    assert(right.update(false, 5000) == Gesture::none);
    assert(right.update(false, 5030) == Gesture::none);

    using scale::CalibrationStatus;
    using scale::CalibrationStep;
    scale::Calibration calibration;
    calibration.capture(0);
    calibration.capture(4000); // Repeat taps cannot prolong an attempt.
    calibration.update(std::nullopt, 5000);
    assert(calibration.step() == CalibrationStep::empty);
    assert(calibration.status() == CalibrationStatus::unstable);
    calibration.capture(6000);
    for (std::uint32_t now = 6000; now <= 11000; now += 100) {
        calibration.update(8388607, now);
    }
    assert(calibration.status() == CalibrationStatus::unstable);

    capture_stable(calibration, 447400, 12000);
    assert(calibration.step() == CalibrationStep::reference);
    capture_stable(calibration, 447400, 13000);
    assert(calibration.step() == CalibrationStep::reference);
    assert(calibration.status() == CalibrationStatus::wrong_load);
    capture_stable(calibration, 642400, 14000);
    assert(calibration.step() == CalibrationStep::repeat_empty);
    assert(std::abs(calibration.factor() - 1950) < 0.001);
    capture_stable(calibration, 642400, 15000);
    assert(calibration.step() == CalibrationStep::repeat_empty);
    assert(calibration.status() == CalibrationStatus::zero_shift);
    capture_stable(calibration, 447500, 16000);
    assert(calibration.step() == CalibrationStep::repeat_reference);
    capture_stable(calibration, 641400, 17000);
    assert(calibration.step() == CalibrationStep::repeat_empty);
    assert(calibration.status() == CalibrationStatus::repeat_failed);
    capture_stable(calibration, 447500, 18000);
    capture_stable(calibration, 642560, 19000);
    assert(calibration.step() == CalibrationStep::confirm);
    assert(std::abs(calibration.zero() - 447500) < 0.001);
    assert(std::abs(calibration.measured_grams() - 100.03) < 0.01);
    calibration.save_failed();
    assert(calibration.step() == CalibrationStep::confirm);
    assert(calibration.status() == CalibrationStatus::save_failed);
}
