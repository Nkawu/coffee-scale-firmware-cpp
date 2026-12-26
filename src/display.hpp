#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "driver/i2c_master.h"
#include "ble.hpp"
#include "scale/calibration.hpp"

namespace scale {

class Display {
public:
    bool initialize();
    void power_off();
    void draw_logo();
    void draw_reading(std::optional<std::int32_t> weight, const char* message,
                      ble::Status bluetooth, bool stable,
                      std::optional<int> battery, int millivolts, decent::View view);
    void draw_calibration(const Calibration& calibration, std::optional<std::int32_t> raw);
    void draw_battery_diagnostics(bool valid, int counts, int pin_mv, int cell_mv);
    bool flush();

private:
    bool command(std::uint8_t value);
    void pixel(int x, int y);
    void text(const char* value, int x, int y, int pitch = 8, bool bold = false);
    void box(int x, int y, int width, int height, bool filled);
    void weight_glyphs(std::int32_t weight);

    i2c_master_bus_handle_t bus_ = nullptr;
    i2c_master_dev_handle_t device_ = nullptr;
    std::array<std::uint8_t, 1024> frame_{};
    std::array<std::uint8_t, 1024> previous_{};
};

} // namespace scale
