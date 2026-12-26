#include "display.hpp"

#include <cstdio>
#include <cstring>

#include "display_assets.hpp"
#include "scale/board.hpp"

namespace scale {
namespace {

// At 100 Hz a 10 ms timeout is a single tick and can expire at the
// next tick boundary even when a short I2C transfer is still in progress.
constexpr int transfer_timeout_ms = 30;

}

bool Display::command(std::uint8_t value) {
    const std::uint8_t packet[] = {0x80, value};
    return i2c_master_transmit(device_, packet, sizeof(packet), transfer_timeout_ms) == ESP_OK;
}

bool Display::initialize() {
    if (bus_ == nullptr) {
        i2c_master_bus_config_t bus{};
        bus.i2c_port = I2C_NUM_0;
        bus.sda_io_num = static_cast<gpio_num_t>(board::oled_sda);
        bus.scl_io_num = static_cast<gpio_num_t>(board::oled_scl);
        bus.clk_source = I2C_CLK_SRC_DEFAULT;
        bus.glitch_ignore_cnt = 7;
        bus.flags.enable_internal_pullup = true;
        if (i2c_new_master_bus(&bus, &bus_) != ESP_OK) {
            return false;
        }
    }
    if (device_ == nullptr) {
        i2c_device_config_t device{};
        device.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        device.device_address = board::oled_address;
        device.scl_speed_hz = 400000;
        if (i2c_master_bus_add_device(bus_, &device, &device_) != ESP_OK) {
            return false;
        }
    }
    // GME64128-11 SH1107 landscape sequence from the validated Python driver.
    constexpr std::uint8_t setup[] = {0xae, 0x21, 0xdc, 0, 0xa0, 0xc8, 0xa8, 0x7f,
                                      0xd3, 0x60, 0xd5, 0x50, 0xd9, 0xf1, 0xdb, 0x35,
                                      0xad, 0x81, 0x81, 0x10, 0xa4, 0xa6};
    for (auto value : setup) {
        if (!command(value)) {
            return false;
        }
    }
    previous_.fill(0xff);
    draw_logo();
    return flush() && command(0xaf);
}

void Display::power_off() {
    if (device_ != nullptr) {
        command(0xae);
    }
}

void Display::pixel(int x, int y) {
    if (x >= 0 && x < 128 && y >= 0 && y < 64) {
        frame_[y * 16 + x / 8] |= static_cast<std::uint8_t>(1u << (x % 8));
    }
}

bool Display::flush() {
    for (int row = 0; row < 64; ++row) {
        const auto* pixels = frame_.data() + row * 16;
        auto* prior = previous_.data() + row * 16;
        if (std::memcmp(pixels, prior, 16) == 0) {
            continue;
        }
        const std::uint8_t address[] = {0, 0xb0, static_cast<std::uint8_t>(row & 0xf),
                                       static_cast<std::uint8_t>(0x10 | (row >> 4))};
        std::uint8_t packet[17] = {0x40};
        std::memcpy(packet + 1, pixels, 16);
        if (i2c_master_transmit(device_, address, sizeof(address), transfer_timeout_ms) != ESP_OK ||
            i2c_master_transmit(device_, packet, sizeof(packet), transfer_timeout_ms) != ESP_OK) {
            return false;
        }
        std::memcpy(prior, pixels, 16);
    }
    return true;
}

void Display::draw_logo() {
    std::memcpy(frame_.data(), assets::logo, frame_.size());
}

void Display::text(const char* value, int x, int y, int pitch, bool bold) {
    for (; *value; ++value, x += pitch) {
        const auto* glyph = std::strchr(assets::font_chars, *value);
        if (!glyph) {
            continue;
        }
        for (int row = 0; row < 7; ++row) {
            const auto mask = assets::font[glyph - assets::font_chars][row];
            for (int col = 0; col < 5; ++col) {
                if (mask & (1u << (4 - col))) {
                    pixel(x + col, y + row);
                    if (bold) {
                        pixel(x + col, y + row + 1);
                    }
                }
            }
        }
    }
}

void Display::box(int x, int y, int width, int height, bool filled) {
    for (int row = 0; row < height; ++row) {
        for (int col = 0; col < width; ++col) {
            if (filled || row == 0 || row == height - 1 || col == 0 || col == width - 1) {
                pixel(x + col, y + row);
            }
        }
    }
}

void Display::weight_glyphs(std::int32_t weight) {
    char value[24];
    std::snprintf(value, sizeof(value), "%.2f", weight / 100.0);
    if (std::strlen(value) > 6) {
        std::snprintf(value, sizeof(value), "%.1f", weight / 100.0);
    }
    const auto size = std::strlen(value);
    if ((size - 1) * 22 + 7 > 118) {
        std::snprintf(value, sizeof(value), "%.2f G", weight / 100.0);
        text(value, 0, 28);
        return;
    }
    int x = 118;
    for (auto i = size; i > 0; --i) {
        const char c = value[i - 1];
        if (c == '.') {
            x -= 7;
            box(x, 43, 4, 4, true);
            continue;
        }
        x -= 22;
        const auto& rows = assets::digits[c == '-' ? 10 : c - '0'];
        for (int row = 0; row < 30; ++row) {
            for (int col = 0; col < 22; ++col) {
                if (rows[row] & (1u << col)) {
                    pixel(x + col, 17 + row);
                }
            }
        }
    }
    for (int row = 0; row < 15; ++row) {
        for (int col = 0; col < 10; ++col) {
            if (assets::gram[row] & (1u << col)) {
                pixel(117 + col, 32 + row);
            }
        }
    }
}

void Display::draw_reading(std::optional<std::int32_t> weight, const char* message,
                           ble::Status bluetooth, bool stable,
                           std::optional<int> battery, int millivolts, decent::View view) {
    frame_.fill(0);
    if (bluetooth == ble::Status::error) {
        text("BT ERROR", 2, 4, 6);
    } else {
        if (bluetooth == ble::Status::advertising || bluetooth == ble::Status::connected) {
            constexpr std::uint8_t rune[] = {
                0x08, 0x38, 0x49, 0x2a, 0x1c, 0x08, 0x1c, 0x2a, 0x49, 0x38, 0x08
            };
            for (int row = 0; row < 11; ++row) {
                for (int col = 0; col < 7; ++col) {
                    if (rune[row] & (1u << col)) {
                        pixel(2 + col, 2 + row);
                    }
                }
            }
            if (bluetooth == ble::Status::connected) {
                box(10, 6, 3, 3, true);
            }
        }
        text(weight ? (stable ? "STABLE" : "MOVING") : "--", 19, 4, 6);
    }

    box(85, 3, 13, 9, false);
    box(98, 6, 1, 3, true);
    char charge[12];
    char voltage[12];
    if (battery) {
        for (int bar = 0; bar < (*battery + 10) / 20; ++bar) {
            box(87 + bar * 2, 5, 1, 5, true);
        }
        std::snprintf(charge, sizeof(charge), "%d%%", *battery);
        std::snprintf(voltage, sizeof(voltage), "%.1fV", millivolts / 1000.0);
    } else {
        std::strcpy(charge, "--%");
        std::strcpy(voltage, "-.-V");
    }
    text(voltage, 58, 4, 6);
    text(charge, 128 - 6 * static_cast<int>(std::strlen(charge)), 4, 6);

    for (int row = 0; row < 9; ++row) {
        for (int col = 0; col < 7; ++col) {
            const auto bit = 1u << col;
            if (assets::left_button[row] & bit) {
                pixel(2 + col, 53 + row);
            }
            if (assets::right_button[row] & bit) {
                pixel(119 + col, 53 + row);
            }
        }
    }
    if (view.timer_seconds) {
        char timer[12];
        const unsigned seconds = *view.timer_seconds;
        std::snprintf(timer, sizeof(timer), "%02uM %02uS", seconds / 60, seconds % 60);
        text(timer, 14, 54, 6);
    } else {
        text("HOLD SLEEP", 14, 54, 6);
    }
    text("TARE", 91, 54, 6);
    for (int x = 2; x < 126; ++x) {
        pixel(x, 14);
        pixel(x, 50);
    }
    if (weight) {
        if (view.show_weight) weight_glyphs(*weight);
    } else {
        text(message, 0, 28);
    }
}

void Display::draw_calibration(const Calibration& calibration, std::optional<std::int32_t> raw) {
    constexpr const char* prompts[] = {
        "EMPTY PLATFORM", "PLACE 100 G", "REMOVE WEIGHT", "REPLACE 100 G", "REPEAT CHECK PASSED"
    };
    constexpr const char* messages[] = {
        "", "HOLD STILL", "UNSTABLE - RETRY", "CHECK 100 G WEIGHT", "CHECK EMPTY PLATFORM",
        "CHECK FAILED - RETRY", "SAVE FAILED - RETRY"
    };
    const bool confirming = calibration.step() == CalibrationStep::confirm;
    const auto status = calibration.status();
    frame_.fill(0);
    text("CAL 100 G", 2, 3, 6);
    text("HOLD R ADC", 66, 3, 6);
    text(prompts[static_cast<unsigned>(calibration.step())], 2, 16, 6, /*bold=*/true);
    char line[24];
    if (confirming) {
        std::snprintf(line, sizeof(line), "%.2f G  %.1f C/G", calibration.measured_grams(),
                      calibration.factor());
    } else if (raw) {
        std::snprintf(line, sizeof(line), "RAW %ld", static_cast<long>(*raw));
    } else {
        std::strcpy(line, "WAITING FOR HX711");
    }
    text(line, 2, 28, 6);
    text(messages[static_cast<unsigned>(status)], 2, 40, 6);
    text(confirming ? "R SAVE   L CANCEL" : "R SAMPLE   L EXIT", 2, 54, 6);
}

void Display::draw_battery_diagnostics(bool valid, int counts, int pin_mv, int cell_mv) {
    frame_.fill(0);
    text("BATTERY ADC", 2, 3);
    if (valid) {
        char line[20];
        std::snprintf(line, sizeof(line), "RAW  %d", counts);
        text(line, 2, 16);
        std::snprintf(line, sizeof(line), "PIN  %d MV", pin_mv);
        text(line, 2, 28);
        std::snprintf(line, sizeof(line), "CELL %d MV", cell_mv);
        text(line, 2, 40);
    } else {
        text("WAITING FOR ADC", 2, 28);
    }
    text("R BACK   L EXIT", 2, 54, 6);
}

} // namespace scale
