#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace scale {

constexpr std::int32_t signed_sample(std::uint32_t bits) {
    const auto value = static_cast<std::int32_t>(bits & 0xffffffu);
    return value >= 0x800000 ? value - 0x1000000 : value;
}

constexpr bool saturated_sample(std::int32_t raw) {
    return raw == -8388608 || raw == 8388607;
}

inline std::optional<std::int32_t> round_weight(double grams) {
    if (!std::isfinite(grams)) {
        return std::nullopt;
    }
    // Match Python ties-to-even and avoid a float-to-integer overflow.
    const double steps = grams / 0.05;
    const double whole = std::floor(steps);
    const double fraction = steps - whole;
    const bool up = fraction > 0.5 || (fraction == 0.5 && std::fmod(whole, 2.0) != 0);
    const double hundredths = (whole + (up ? 1 : 0)) * 5;
    if (hundredths < std::numeric_limits<std::int32_t>::min() ||
        hundredths > std::numeric_limits<std::int32_t>::max()) {
        return std::nullopt;
    }
    return static_cast<std::int32_t>(hundredths);
}

class WeightFilter {
public:
    void reset(double grams, std::uint32_t now_ms) {
        estimate_ = grams;
        velocity_ = 0;
        last_ms_ = now_ms;
    }

    double update(double grams, std::uint32_t now_ms) {
        if (!std::isfinite(grams)) {
            return grams; // round_weight rejects this without poisoning the next sample.
        }
        const auto elapsed = now_ms - last_ms_.value_or(now_ms);
        if (!last_ms_ || elapsed > 500 || std::abs(grams - estimate_) >= 1.0) {
            // First frame, sensor recovery, or a distinct load change.
            reset(grams, now_ms);
            return estimate_;
        }
        if (elapsed == 0) {
            return estimate_;
        }
        last_ms_ = now_ms;

        // Alpha-beta tracking with a repeated pole, adjusted for the actual
        // interval between HX711 frames. Decay flow to limit drift at cutoff.
        const double dt = elapsed / 1000.0;
        const double pole = std::exp(-dt / tracking_seconds);
        const double alpha = 1 - pole * pole;
        const double beta = (1 - pole) * (1 - pole);
        velocity_ *= std::exp(-dt / decay_seconds);
        const double predicted = estimate_ + velocity_ * dt;
        const double residual = grams - predicted;
        const double next = predicted + alpha * residual;
        if (next < std::min(estimate_, grams) || next > std::max(estimate_, grams)) {
            // Flow stopped or reversed. Discard momentum and follow the sample.
            velocity_ = 0;
            estimate_ += alpha * (grams - estimate_);
        } else {
            velocity_ += beta * residual / dt;
            estimate_ = next;
        }
        return estimate_;
    }

private:
    static constexpr double tracking_seconds = 0.300;
    static constexpr double decay_seconds = 0.600;
    double estimate_ = 0;
    double velocity_ = 0; // grams per second
    std::optional<std::uint32_t> last_ms_;
};

} // namespace scale
