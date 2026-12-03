idf_component_register(
    SRCS "main.cpp" "startup_stability.cpp" "display.cpp" "battery.cpp" "ble.cpp" "calibration.cpp"
    INCLUDE_DIRS "../include"
    PRIV_REQUIRES bt esp_adc esp_driver_gpio esp_driver_i2c esp_timer log nvs_flash
)
