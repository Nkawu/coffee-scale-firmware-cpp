#pragma once

#include <cstdint>
#include <optional>

namespace scale::ble {

enum class Status { inactive, advertising, connected, error };

bool initialize();
bool connected();
Status status();
// Returns true when a weight update was requested from NimBLE.
bool service(std::optional<std::int32_t> hundredths, std::optional<int> battery, bool notify);
void quiesce();

} // namespace scale::ble
