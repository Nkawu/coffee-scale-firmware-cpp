#pragma once

#include <cstdint>
#include <optional>

namespace scale::ble {

enum class Status { inactive, advertising, connected, error };

bool initialize();
bool connected();
Status status();
void service(std::optional<std::int32_t> hundredths, std::optional<int> battery);
void quiesce();

} // namespace scale::ble
