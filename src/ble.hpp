#pragma once

#include <cstdint>
#include <optional>

#include "scale/decent.hpp"

namespace scale::ble {

#ifdef SCALE_DECENT
decent::Update update_decent(std::uint32_t now, std::optional<std::int32_t> weight, bool stable,
                             bool fresh, std::optional<int> battery, decent::Taps taps);
#endif

enum class Status { inactive, advertising, connected, error };

bool initialize();
bool connected();
Status status();
// Returns true when a weight update was requested from NimBLE.
bool service(std::optional<std::int32_t> hundredths, std::optional<int> battery, bool notify);
void quiesce();

} // namespace scale::ble
