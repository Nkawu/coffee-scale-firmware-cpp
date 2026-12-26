# DIY Smart Coffee and Espresso Scale

This repository contains the C++ firmware and documentation for a remixed version of the ESP32-based scale originally designed by **Valentin Bersier**. The companion web app in the original project connects to the scale over BLE.

- Valentin Bersier's original [coffee-scale-app firmware and web app](https://github.com/beeb/coffee-scale-app)
- [Nkawu’s MicroPython firmware](https://github.com/Nkawu/coffee-scale-firmware), the basis for this PlatformIO port

This firmware targets the **EzSBC ESP32 Feather** with an HX711 load-cell interface and a 128 × 64 SH1107 OLED. It supports 32-bit BLE weight reporting, voltage-based battery estimation, and deep sleep.

![Assembled coffee scale with a glass on the platform and the OLED lit](docs/images/scale2.png)

## Documentation

See the [Coffee scale Wiki](https://github.com/Nkawu/coffee-scale-firmware-cpp/wiki) for the build and operating guides.

- [Bill of materials](https://github.com/Nkawu/coffee-scale-firmware-cpp/wiki/Bill-of-materials) and [printed parts](https://github.com/Nkawu/coffee-scale-firmware-cpp/wiki/Printed-parts)
- [Assembly and wiring](https://github.com/Nkawu/coffee-scale-firmware-cpp/wiki/Assembly-and-wiring)
- [USB flashing and startup checks](https://github.com/Nkawu/coffee-scale-firmware-cpp/wiki/Flash-the-firmware)
- [Weighing, Bluetooth and button controls](https://github.com/Nkawu/coffee-scale-firmware-cpp/wiki/Operate-and-calibrate)

### On-screen calibration

Follow the Wiki's [illustrated 100 g calibration guide](https://github.com/Nkawu/coffee-scale-firmware-cpp/wiki/Operate-and-calibrate#on-screen-calibration).

## Build and test

Use PlatformIO Core 6.2.0 with Python 3.12 and a C++17 host compiler. The pioarduino platform pinned in `platformio.ini` supplies the native ESP-IDF 5.5.6 SDK and tools. [PlatformIO setup and checkout path requirements](https://github.com/Nkawu/coffee-scale-firmware-cpp/wiki/Flash-the-firmware#build-the-c-firmware)

```sh
pio run -e ezsbc_feather

c++ -std=c++17 -Wall -Wextra -Werror -pedantic -I include \
    src/startup_stability.cpp src/calibration.cpp test/core_test.cpp \
    -o /tmp/coffee-scale-core-test
/tmp/coffee-scale-core-test
```

On macOS, if Command Line Tools cannot find the C++ standard library headers, add `-nostdinc++ -isystem "$(xcrun --show-sdk-path)/usr/include/c++/v1"` to the host command.

[Migration notes and hardware checks](docs/migration-plan.md) · [Optional Decent Scale build and Beanconqueror test](docs/decent-scale.md)

## Source and license

The reference release is [MicroPython PR #7 as merged](https://github.com/Nkawu/coffee-scale-firmware/commit/c8ca6912f3d1942b19178db824b525892642a7a6). The stability check adapts startup behavior from [Valentin Bersier's Rust firmware](https://github.com/beeb/coffee-scale-app/blob/bc54428ad446d59156ffcab91395c8c61ca8b332/rs/src/weight.rs). Both projects use the MIT license. See [LICENSE](LICENSE) for their notices.
