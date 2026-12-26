#pragma once

#include <array>
#include <cstdint>

namespace scale::protocol {

// Beanconqueror selects the signed 32-bit driver by this advertised name.
inline constexpr char device_name[] = "coffee-scale";
inline constexpr std::uint16_t weight_service = 0x181d;
inline constexpr std::uint16_t weight_characteristic = 0x2a9d;
inline constexpr std::uint16_t battery_service = 0x180f;
inline constexpr std::uint16_t battery_characteristic = 0x2a19;

using WeightPayload = std::array<std::uint8_t, 4>;

// Wire format shared by the finished MicroPython firmware and upstream Rust.
constexpr WeightPayload encode_weight(std::int32_t hundredths) {
    const auto value = static_cast<std::uint32_t>(hundredths);
    return {static_cast<std::uint8_t>(value >> 24),
            static_cast<std::uint8_t>(value >> 16),
            static_cast<std::uint8_t>(value >> 8),
            static_cast<std::uint8_t>(value)};
}

} // namespace scale::protocol
