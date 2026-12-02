#include <cassert>
#include <cstdint>
#include <limits>

#include "scale/protocol.hpp"
#include "scale/startup_stability.hpp"

using scale::StartupStability;
using scale::StartupState;
using scale::protocol::encode_weight;
using scale::protocol::WeightPayload;

int main() {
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
}
