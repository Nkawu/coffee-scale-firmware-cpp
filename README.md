# Coffee Scale Firmware (C++)

PlatformIO port of [Nkawu's MicroPython coffee scale firmware](https://github.com/Nkawu/coffee-scale-firmware) for the EzSBC ESP32 Feather, HX711 and GME64128-11 OLED. The scale uses the existing [coffee scale web app](https://github.com/beeb/coffee-scale-app) through BLE.

This is the migration starter. It contains the device profile, signed weight wire encoding and a bounded startup stability check adapted from the Rust firmware. The ESP32 entry point only prints startup diagnostics. Weighing, display, BLE and power drivers are planned in the [migration plan](docs/migration-plan.md). Continue using MicroPython on the scale until hardware acceptance.

## Build and test

Use PlatformIO Core 6.2.0 and a C++17 host compiler.

```sh
pio run -e ezsbc_feather

c++ -std=c++17 -Wall -Wextra -Werror -pedantic -I include \
    src/startup_stability.cpp test/core_test.cpp -o /tmp/coffee-scale-core-test
/tmp/coffee-scale-core-test
```

[PlatformIO's ESP-IDF integration](https://docs.platformio.org/en/stable/frameworks/espidf.html#limitations) requires a project path without spaces. For this Mac's workspace under `/Volumes/Macintosh Blade/`, use a checkout or real copy in a path without spaces for the device build. If placing both the project and PlatformIO Core directory under `/tmp` on macOS, use `/tmp` consistently. Mixing `/private/tmp` with the paths CMake reports under `/tmp` can make PlatformIO report duplicate object targets. If macOS Command Line Tools cannot find the C++ standard library headers, add `-nostdinc++ -isystem "$(xcrun --show-sdk-path)/usr/include/c++/v1"` to the host command.

## Source and license

The reference release is [MicroPython PR #7 as merged](https://github.com/Nkawu/coffee-scale-firmware/commit/c8ca6912f3d1942b19178db824b525892642a7a6). The stability check adapts startup behavior from [Valentin Bersier's Rust firmware](https://github.com/beeb/coffee-scale-app/blob/bc54428ad446d59156ffcab91395c8c61ca8b332/rs/src/weight.rs). Both projects use the MIT license. See [LICENSE](LICENSE) for their notices.
