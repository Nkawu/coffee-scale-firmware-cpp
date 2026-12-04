# DIY Smart Coffee and Espresso Scale

This repository contains the C++ firmware for the ESP32-based scale originally designed by **Valentin Bersier**. It is a PlatformIO port of Nkawu's MicroPython firmware. The companion web app in the original project connects to the scale over BLE. [Original project and web app](https://github.com/beeb/coffee-scale-app) · [MicroPython firmware](https://github.com/Nkawu/coffee-scale-firmware)

## Documentation

The Wiki covers the bill of materials, printed parts, assembly and wiring, USB flashing, and day-to-day operation and calibration. [Coffee scale Wiki](https://github.com/Nkawu/coffee-scale-firmware-cpp/wiki)

## Modification details

The 3D-printed housing files are available on Printables. [Bluetooth Espresso Scale ESP32 Feather based](https://www.printables.com/model/213101-bluetooth-espresso-scale-esp32-feather-based)

The scale uses an **EzSBC ESP32 Feather** for low-power deep sleep, an HX711 load-cell interface, and a GME64128-11 OLED with an SH1107 controller. The firmware supports 32-bit BLE weight reporting and voltage-based battery estimation. [EzSBC ESP32 Feather](https://www.ezsbc.com/product/esp32-feather/)

The housing uses two front-panel buttons and deep sleep in place of a power switch. Hold **left** for one second to sleep. Press **right** to wake, or tap it while the scale is awake to tare. While the scale is displaying a weight, hold **right** for two seconds to enter calibration. Both buttons use the ESP32's internal pull-down resistors.

Keep the platform empty at startup so the scale can tare. [Migration plan and hardware checks](docs/migration-plan.md)

## Weighing screen

![Scale OLED showing 36.50 g, connected Bluetooth, stable weight, five battery bars at 4.2V and 100%, and the L HOLD SLEEP and TARE R button hints](docs/images/scale-oled-layout.png)

## Build and test

Use PlatformIO Core 6.2.0 with Python 3.12 and a C++17 host compiler. The pioarduino platform pinned in `platformio.ini` supplies the native ESP-IDF 5.5.6 SDK and tools.

```sh
pio run -e ezsbc_feather

c++ -std=c++17 -Wall -Wextra -Werror -pedantic -I include \
    src/startup_stability.cpp src/calibration.cpp test/core_test.cpp \
    -o /tmp/coffee-scale-core-test
/tmp/coffee-scale-core-test
```

[PlatformIO's ESP-IDF integration](https://docs.platformio.org/en/stable/frameworks/espidf.html#limitations) requires a project path without spaces. For this Mac's workspace under `/Volumes/Macintosh Blade/`, use a checkout or real copy in a path without spaces for the device build. On macOS, use physical paths for the project and PlatformIO Core directories. Run `pwd -P` inside each directory to resolve aliases such as `/tmp` and `/var` before building. If macOS Command Line Tools cannot find the C++ standard library headers, add `-nostdinc++ -isystem "$(xcrun --show-sdk-path)/usr/include/c++/v1"` to the host command.

## Install and verify

Before replacing MicroPython, identify the scale's serial port and verify a full flash backup against the device. The native build replaces the bootloader, partition table and application. Keep the backup private for rollback. Upload with `pio run -e ezsbc_feather -t upload --upload-port <port>` and check startup on the 115200 baud console. A successful startup reports `HX711 tare done` and a `weight_valid=1` status. Visually verify the OLED, compare a reference weight in Bluefy, then check left-button sleep, right-button wake with the platform empty, and app reconnection.

## On-screen calibration

Use a 100 g reference weight. Start with the scale awake and the platform empty. If it shows `PRESS TARE`, tap **right** once first.

### 1. Capture the empty platform

![EMPTY PLATFORM with R SAMPLE and L EXIT](docs/images/calibration-01-empty.png)

Hold **right** for two seconds to enter calibration, then release. At `EMPTY PLATFORM`, tap **right** once to capture zero.

### 2. Place the 100 g weight

![PLACE 100 G with R SAMPLE and L EXIT](docs/images/calibration-02-reference.png)

Center the reference weight on the platform. Let it settle, then tap **right** once.

### 3. Remove the weight

![REMOVE WEIGHT with R SAMPLE and L EXIT](docs/images/calibration-03-remove.png)

Take the weight completely off. Once the empty platform is steady, tap **right** once to check zero again.

### 4. Put the weight back

![REPLACE 100 G with R SAMPLE and L EXIT](docs/images/calibration-04-replace.png)

Center the same weight again. Let it settle, then tap **right** once to verify the reading.

### 5. Save the calibration

![REPEAT CHECK PASSED showing 100.00 g with R SAVE and L CANCEL](docs/images/calibration-05-save.png)

Tap **right** to save or **left** to cancel. You can leave the weight on while saving. The saved calibration survives restarts.

Wait for the next prompt before moving the weight. If `UNSTABLE - RETRY` appears, let the platform settle and tap **right** again. If `CHECK 100 G WEIGHT` keeps appearing, tap **left** to exit and start over with an empty platform. If you open `BATTERY ADC`, tap **right** to return.

## Source and license

The reference release is [MicroPython PR #7 as merged](https://github.com/Nkawu/coffee-scale-firmware/commit/c8ca6912f3d1942b19178db824b525892642a7a6). The stability check adapts startup behavior from [Valentin Bersier's Rust firmware](https://github.com/beeb/coffee-scale-app/blob/bc54428ad446d59156ffcab91395c8c61ca8b332/rs/src/weight.rs). Both projects use the MIT license. See [LICENSE](LICENSE) for their notices.
