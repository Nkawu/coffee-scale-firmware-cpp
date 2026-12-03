#include "scale/startup_stability.hpp"

#include <algorithm>
#include <cmath>

namespace scale {
namespace {

constexpr std::uint32_t timeout_ms = 5000;
constexpr std::uint32_t min_window_ms = 900;
constexpr std::uint32_t max_sample_gap_ms = 500;
constexpr double max_span_grams = 0.100001;

} // namespace

StartupStability::StartupStability(std::uint32_t started_ms)
    : started_ms_(started_ms) {}

StartupState StartupStability::status(std::uint32_t now_ms) const {
    if (result_ == StartupState::waiting && now_ms - started_ms_ >= timeout_ms) {
        return StartupState::timed_out;
    }
    return result_;
}

std::optional<double> StartupStability::average() const {
    if (result_ != StartupState::stable) {
        return std::nullopt;
    }
    double sum = 0;
    for (const auto& sample : samples_) {
        sum += sample.grams;
    }
    return sum / sample_count;
}

StartupState StartupStability::observe(double grams, std::uint32_t now_ms) {
    result_ = status(now_ms);
    if (result_ != StartupState::waiting) {
        return result_;
    }
    if (!std::isfinite(grams)) {
        size_ = 0;
        return result_;
    }

    // Skip closely spaced samples so the fixed window can span about a second,
    // also when the HX711 is configured for a faster conversion rate.
    if (size_ != 0) {
        const auto last = (next_ + sample_count - 1) % sample_count;
        const auto elapsed = now_ms - samples_[last].at_ms;
        if (elapsed > max_sample_gap_ms) {
            size_ = 0;
        } else if (elapsed < min_window_ms / (sample_count - 1)) {
            return result_;
        }
    }

    samples_[next_] = {grams, now_ms};
    next_ = (next_ + 1) % sample_count;
    size_ = std::min(size_ + 1, sample_count);
    if (size_ == sample_count && now_ms - samples_[next_].at_ms >= min_window_ms) {
        auto low = grams;
        auto high = grams;
        for (const auto& sample : samples_) {
            low = std::min(low, sample.grams);
            high = std::max(high, sample.grams);
        }
        if (high - low <= max_span_grams) {
            result_ = StartupState::stable;
        }
    }
    return result_;
}

} // namespace scale
