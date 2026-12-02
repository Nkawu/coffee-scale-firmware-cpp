#include "esp_log.h"

#include "scale/board.hpp"
#include "scale/protocol.hpp"

extern "C" void app_main() {
    ESP_LOGI("coffee-scale", "PlatformIO starter for EzSBC Feather");
    ESP_LOGI("coffee-scale", "SH1107 %dx%d at 0x%02x, expected BLE name: %s",
             scale::board::oled_width, scale::board::oled_height,
             scale::board::oled_address, scale::protocol::device_name);
    ESP_LOGW("coffee-scale", "Application drivers are pending. Use the MicroPython firmware on the scale.");
}
