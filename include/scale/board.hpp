#pragma once

namespace scale::board {

inline constexpr int hx711_data = 14;
inline constexpr int hx711_clock = 13;
inline constexpr int hx711_gain = 64;
inline constexpr int oled_sda = 23;
inline constexpr int oled_scl = 22;
inline constexpr int oled_address = 0x3c;
inline constexpr int oled_width = 128;
inline constexpr int oled_height = 64;
inline constexpr int tare_wake = 15;
inline constexpr int sleep = 27;
inline constexpr int battery_enable = 2;
inline constexpr int battery_adc = 35;
// Counts per gram for the existing scale, subject to a reference-weight check.
inline constexpr double counts_per_gram = 1957.728;

} // namespace scale::board
