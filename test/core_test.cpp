#include <cassert>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string_view>

#include "scale/protocol.hpp"
#include "decent_test.hpp"
#include "scale/button.hpp"
#include "scale/calibration.hpp"
#include "scale/measurement.hpp"
#include "scale/notification.hpp"
#include "scale/startup_stability.hpp"

using scale::StartupStability;
using scale::StartupState;
using scale::protocol::encode_weight;
using scale::protocol::WeightPayload;

static_assert(std::string_view{scale::protocol::device_name} == "coffee-scale");
static_assert(scale::protocol::weight_service == 0x181d);
static_assert(scale::protocol::weight_characteristic == 0x2a9d);

void capture_stable(scale::Calibration& calibration, std::int32_t raw, std::uint32_t now) {
    calibration.capture(now);
    for (std::uint32_t elapsed = 0; elapsed <= 900; elapsed += 100) {
        calibration.update(raw, now + elapsed);
    }
}

void test_dosing() {
    scale::WeightFilter filter;
    for (unsigned t = 0; t <= 5000; t += 100) {
        assert(filter.update(0, t) == 0);
    }
    assert(scale::round_weight(filter.update(0.15, 5100)) == 5);
    assert(scale::round_weight(filter.update(0.15, 5200)) == 10);
    assert(scale::round_weight(filter.update(0.15, 5300)) == 15);
    assert(filter.update(18, 5400) == 18);
    assert(filter.update(17, 5500) == 17);
    assert(filter.update(0, 5600) == 0);

    // Alternating +/- 40 mg of vibration should settle inside one grid cell.
    filter.reset(18, 6000);
    for (unsigned i = 1; i <= 50; ++i) {
        const auto grams = filter.update(18 + (i % 2 ? 0.04 : -0.04), 6000 + i * 100);
        assert(scale::round_weight(grams) == 1800);
    }
}

void test_shot(unsigned interval_ms) {
    scale::WeightFilter filter;
    filter.reset(0, 0);
    double value = 0;
    for (unsigned t = interval_ms; t <= 18000; t += interval_ms) {
        const double raw = t * 0.002; // 2 g/s up to 36 g
        const auto next = filter.update(raw, t);
        assert(value <= next && next <= raw);
        if (t >= 1000) {
            assert(raw - next <= 0.2);
        }
        value = next;
    }
    for (unsigned t = interval_ms; t <= 200; t += interval_ms) {
        const auto next = filter.update(36, 18000 + t);
        assert(value <= next && next <= 36);
        value = next;
    }
    assert(scale::round_weight(value) == 3600);
    assert(filter.update(-75, 18300) == -75); // Lift a tared cup.
    assert(filter.update(-75, 18400) == -75);
}

void test_tracking() {
    scale::WeightFilter filter;
    filter.reset(0, 0);
    double prior = 0;
    double variation = 0;
    for (unsigned i = 1; i <= 100; ++i) {
        const auto grams = filter.update(0.2 * i + (i % 2 ? 0.05 : -0.05), i * 100);
        if (i > 10) {
            variation += std::abs((grams - prior) - 0.2);
        }
        prior = grams;
    }
    assert(variation / 90 < 0.05); // Raw increments deviate by 0.10 g.

    // Tare clears momentum. Invalid and duplicate timestamps cannot corrupt it.
    filter.reset(0, 10100);
    assert(filter.update(0, 10200) == 0);
    assert(!scale::round_weight(filter.update(std::numeric_limits<double>::quiet_NaN(), 10250)));
    assert(filter.update(0.2, 10200) == 0);
    assert(filter.update(0.2, 10300) > 0);
    assert(filter.update(0.3, 11000) == 0.3); // Reacquire after a gap.
    assert(filter.update(0.3, 11100) == 0.3);

    filter.reset(0, std::numeric_limits<std::uint32_t>::max() - 49);
    assert(scale::round_weight(filter.update(0.15, 50)) == 5);
}

void test_notifications() {
    scale::NotificationPacer pacer;
    assert(!pacer.due(0, false, true)); // Startup or incomplete tare.
    assert(pacer.due(100, true, true));
    assert(!pacer.due(200, true, false)); // No replay on a housekeeping tick.
    assert(pacer.due(210, true, true));
    assert(!pacer.due(230, true, true));
    assert(!pacer.due(250, true, true));
    assert(pacer.due(260, true, false)); // Only the latest pending value.
    assert(!pacer.due(310, true, false));
    assert(pacer.due(320, true, true));
    assert(!pacer.due(330, true, true));
    assert(!pacer.due(340, false, false)); // Fault or calibration cancels pending.
    assert(!pacer.due(400, true, false));
    assert(pacer.due(410, true, true));
    assert(pacer.due(std::numeric_limits<std::uint32_t>::max() - 29, true, true));
    assert(!pacer.due(19, true, true));
    assert(pacer.due(20, true, false));
}

void test_stream(unsigned hz) {
    // Replay 10 or 80 Hz input on a 10 ms polling loop, with a 20 ms OLED
    // stall every 100 ms. Check the rounded results a BLE client would see.
    scale::WeightFilter filter;
    scale::NotificationPacer pacer;
    filter.reset(0, 0);
    unsigned frames = 0;
    unsigned sent = 0;
    unsigned last_send = 0;
    unsigned last_frame_sent = 0;
    double grams = 0;
    for (unsigned t = 10; t <= 10000; t += 10) {
        if (t % 100 == 10) {
            continue;
        }
        const bool fresh = t * hz >= (frames + 1) * 1000;
        if (fresh) {
            ++frames;
            grams = filter.update(t * 0.002, t);
        }
        if (pacer.due(t, true, fresh)) {
            assert(frames > last_frame_sent);
            assert(sent == 0 || t - last_send >= 50);
            const double reported = *scale::round_weight(grams) / 100.0;
            assert(std::abs(t * 0.002 - reported) <= 0.25);
            last_frame_sent = frames;
            last_send = t;
            ++sent;
        }
    }
    assert(sent == (hz == 10 ? 100u : 200u));
}

int main() {
    test_decent();
    assert(scale::signed_sample(0x7fffff) == 8388607);
    assert(scale::signed_sample(0x800000) == -8388608);
    assert(scale::signed_sample(0xffffff) == -1);
    assert(scale::saturated_sample(-8388608));
    assert(scale::saturated_sample(8388607));
    assert(!scale::saturated_sample(0));
    assert(scale::round_weight(693.0) == 69300);
    assert(scale::round_weight(-693.0) == -69300);
    assert(scale::round_weight(0.125) == 10);
    assert(scale::round_weight(-0.125) == -10);
    assert(!scale::round_weight(21474836.50));
    assert(!scale::round_weight(std::numeric_limits<double>::max()));
    assert(!scale::round_weight(std::numeric_limits<double>::quiet_NaN()));

    test_dosing();
    test_shot(100);
    test_shot(20);
    test_tracking();
    test_notifications();
    test_stream(10);
    test_stream(80);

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
