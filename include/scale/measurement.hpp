#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace scale {

constexpr std::int32_t signed_sample(std::uint32_t bits) {
    const auto value = static_cast<std::int32_t>(bits & 0xffffffu);
    return value >= 0x800000 ? value - 0x1000000 : value;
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
    void reset(double grams = 0) {
        estimate_ = grams;
        error_ = measurement_error;
    }

    double update(double grams) {
        const double gain = error_ / (error_ + measurement_error);
        const double delta = gain * (grams - estimate_);
        estimate_ += delta;
        error_ = (1 - gain) * error_ + std::abs(delta) * 0.1;
        return estimate_;
    }

private:
    static constexpr double measurement_error = 0.03;
    double estimate_ = 0;
    double error_ = measurement_error;
};

} // namespace scale
