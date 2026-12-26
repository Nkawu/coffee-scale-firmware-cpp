#pragma once

#include <cstdint>
#include <optional>

namespace scale {

// The caller owns the latest weight. Coalesce faster frames into one pending
// update, even if successive frames round to the same weight.
class NotificationPacer {
public:
    bool due(std::uint32_t now, bool weighing, bool fresh, std::uint32_t interval_ms = 50) {
        pending_ = weighing && (pending_ || fresh);
        if (!pending_ || (last_ms_ && now - *last_ms_ < interval_ms)) {
            return false;
        }
        last_ms_ = now;
        pending_ = false;
        return true;
    }

private:
    std::optional<std::uint32_t> last_ms_;
    bool pending_ = false;
};

} // namespace scale
