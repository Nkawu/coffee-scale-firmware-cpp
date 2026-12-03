#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace scale {

enum class StartupState { waiting, stable, timed_out };

// A fixed-size startup gate for cold boot and deep-sleep wake.
// The owner passes monotonic milliseconds and calls status even without samples.
class StartupStability {
public:
    explicit StartupStability(std::uint32_t started_ms);
    StartupState observe(double grams, std::uint32_t now_ms);
    StartupState status(std::uint32_t now_ms) const;
    std::optional<double> average() const;

private:
    static constexpr std::size_t sample_count = 10;
    struct Sample {
        double grams;
        std::uint32_t at_ms;
    };

    std::array<Sample, sample_count> samples_{};
    std::uint32_t started_ms_;
    std::size_t next_ = 0;
    std::size_t size_ = 0;
    StartupState result_ = StartupState::waiting;
};

} // namespace scale
