# MicroPython to C++ migration

Use the final MicroPython release as the reference for the installed scale. Build a native ESP-IDF C++ application through PlatformIO, with NimBLE for the existing browser protocol. Start with portable measurement and state logic, then add one peripheral at a time. First flash the complete candidate after its build, fault checks and rollback procedure are ready.

| Source | Revision and role |
| --- | --- |
| Nkawu MicroPython | [`c8ca691`](https://github.com/Nkawu/coffee-scale-firmware/commit/c8ca6912f3d1942b19178db824b525892642a7a6), merged PR #7. Hardware, user workflow, fault behavior and tests. |
| beeb Rust and browser | [`bc54428`](https://github.com/beeb/coffee-scale-app/tree/bc54428ad446d59156ffcab91395c8c61ca8b332), inspected upstream HEAD. Last Rust change [`6550dc7`](https://github.com/beeb/coffee-scale-app/commit/6550dc70a3503e0d58f4b8a15106c3a1675f95dd) pins ESP-IDF 5.5.4, updates dependencies and uses Rust edition 2024. |
| C++ toolchain | PlatformIO Core 6.2.0 with [pioarduino Espressif32 55.03.313](https://github.com/pioarduino/platform-espressif32/releases/tag/55.03.313) and its [ESP-IDF 5.5.6 package](https://github.com/pioarduino/esp-idf/releases/tag/v5.5.6.261115). This includes the [NimBLE flow-control fix first released in 5.5.4](https://github.com/espressif/esp-idf/issues/18323). |

## Hardware and behavior contract

| Function | Existing EzSBC scale |
| --- | --- |
| ESP32 | Classic ESP32 with EzSBC Feather wiring. PlatformIO's generic `esp32dev` target is a starting profile. Verify board revision, detected flash capacity and crystal before locking the release configuration. |
| HX711 | DOUT GPIO14, PD_SCK GPIO13, channel A gain 64. The MicroPython factor of 1957.728 counts/g was the starting point. The C++ device profile uses 1950.6 counts/g after a two-trial check with a 100 g reference. |
| OLED | GME64128-11 SH1107, 128 × 64 landscape at 0x3C, SDA 23/SCL 22, rotation 0 on the installed panel. Retain 180-degree support and the legacy SSD1306 128 × 32 profile. |
| Buttons | GPIO15 right tare/wake, GPIO27 left sleep, active high with pull-down. Sleep hold about one second, wake on GPIO15 via EXT0. |
| Battery | GPIO2 enables 2:1 divider, GPIO35 ADC1. Samsung ICR18650-26J estimated from voltage. Preserve independent ADC and charge-curve calibration and the 30-second refresh. |

Publish signed big-endian 32-bit hundredths of a gram on 0x181D / 0x2A9D (read and notify). Advertise as `coffee-scale` so Beanconqueror selects its 32-bit driver. The reference name `mpy-coffee` selects its legacy 16-bit driver. Keep the 0.05 g rounding grid and the readable one-byte battery percentage at 0x180F / 0x2A19. Keep the current approximately 100 ms publication schedule initially. Validate values before rounding and encoding, with no legacy 0x1815 service or fabricated zero. The hosted browser has its own recording behavior. Test actual Bluefy connections in addition to unit tests. [Browser decoder](https://github.com/beeb/coffee-scale-app/blob/bc54428ad446d59156ffcab91395c8c61ca8b332/src/lib/bt.svelte.ts)

## Rust updates to carry forward

| Rust behavior | C++ decision |
| --- | --- |
| Ten-sample startup stability check | Adapt it with a real elapsed-time bound. The starter gate samples across at least 900 ms, accepts a 0.10 g window and times out after five seconds even without samples. Tune with actual data. On timeout withhold weight and let the existing recovery/tare workflow continue. A stable platform still needs to be empty at startup. |
| Resets the full Kalman filter on tare | Reset estimate and covariance after successful tare, using the existing filter and tuning initially. Compare the step response against Python before changing the filter model. |
| On-screen raw readings and ADC millivolts | The guided OLED calibration shows raw counts, captures and repeats a 100 g reference measurement, and saves the factor to NVS on confirmation. An ADC page shows raw counts, ADC-pin mV and estimated cell mV. BLE weighing pauses in calibration. The USB console continues to report load-cell and battery diagnostics. |
| ESP-IDF line-calibrated ADC | Adopt ADC1 oneshot and line calibration with explicit eFuse/fallback handling. Double the ADC-pin voltage once for the EzSBC divider. Preserve gated sensing and trimmed sampling; do not reuse the Thing's ADC curve or confuse raw counts with mV. |
| SDK update moves button sampling and BLE scheduling out of interrupts | Use monotonic deadlines and task-context work. Preserve responsiveness of both Feather buttons during HX711 readiness waits. Keep BLE publication paced without a dedicated hardware timer. Retain the Python DOUT pull-up so a disconnected ADC biases toward not-ready. |
| NimBLE connection events and advertising for multiple clients | Start with one client and reconnection parity. Then test bounded two-client capacity, subscription state, ad restart and per-client failure isolation. Treat connection parameter updates as optional and measure Bluefy behavior before adopting Rust's settings. |
| Signed negative fractions on display | Keep the Python formatting and verify -0.xx, clipped-sign cases and large-number fallback in rendering tests. |
| Updated ESP-IDF and Rust dependencies | Use the pinned native SDK above and track SDK differences. Rust crates, the 26 MHz SparkFun settings, GPIO0 button, GPIO34 battery input, SDA21, SSD1306-only layout, 0.10 g rounding and 200 ms notifications are specific to upstream. |

Rust currently waits indefinitely for readiness or stability in parts of its sensor code. It also advertises initial placeholder values and updates the normal battery value at startup. Keep the bounded waits, invalidation, independent recovery paths, periodic battery updates and GPIO sleep behavior from the MicroPython release. [Rust implementation](https://github.com/beeb/coffee-scale-app/tree/bc54428ad446d59156ffcab91395c8c61ca8b332/rs/src)

## Implementation sequence and acceptance

1. **Starter and golden vectors.** The initial repository contains the pinned PlatformIO build, Feather profile, weight byte encoding and a host-tested stability gate. Next extract representative vectors from the 211-test MicroPython suite for signed HX711 frames, gain pulses, ties/rounding, out-of-range handling, battery interpolation and framebuffer layout. Keep portable logic under `include/scale/` and `src/`, with its host tests under `test/`.
2. **Measurement loop.** Add the HX711 adapter and button state machine first. Keep one task in charge of sensor transactions. Use a monotonic deadline for readiness, initially one second per conversion, and preserve the two-second recovery backoff. Allow sleep/tare requests between frames, never midway through a frame. Validate PD_SCK pulse width under FreeRTOS and radio load. Retain 15-sample startup tare and three-sample button tare initially. Preserve the RAM offset after faults and reopen valid measurements only when recovery succeeds. Apply the bounded startup gate before the one-time startup tare and reset the full filter only on successful tare. Verify empty zero, repeated tare, the 100 g reference and safe signed loads near the existing ±693 g checks.
3. **OLED and battery.** Port the approved bean logo with a minimum two-second nonblocking hold, the battery/status rows and the existing weight glyphs. Keep rotation, signed formatting, stale battery handling and headless recovery. Verify that I2C transactions time out and that display faults leave weighing responsive. Use the GPIO2 gate with guaranteed cleanup, preserve the trimmed acquisition and smoothing behavior, and compare calibrated cell voltage against a meter when available. Port diagnostic mode after stable normal operation. Voltage alone still gives an approximate charge percentage.
4. **BLE.** Register NimBLE services and defer advertising until usable weight exists. Clear or invalidate weight and disconnect affected clients on persistent sensor fault. Republish only after recovery, retaining the tare offset. Verify positive and negative notified values, battery read, disconnect/reconnect and a longer Bluefy recording session. Enable multiple clients only after a two-client test passes with disconnects and notification congestion.
5. **Deep sleep.** Port GPIO13 HIGH, RTC pad hold, and explicit hold release before HX711 init. Keep the minimum HIGH interval, disable sensing and the OLED, and check EXT0 setup before entering indefinite sleep. Test fault paths, wake with an empty platform, repeated sleep/wake, and app reconnect. Sleep-current savings remain unmeasured until there is a suitable bench setup.
6. **Hardware release and rollback.** Confirm exact board/flash layout and device identity. Back up and verify the full MicroPython flash image including partitions and NVS, plus a separate filesystem copy and calibration notes. Retain the matching old interpreter image and restore instructions privately. A native build installs a bootloader, partition table and application and may overwrite the MicroPython filesystem. Review actual image offsets against the saved layout. Test USB installation and rollback on spare hardware when available. Flash the production scale after approval and verify the full acceptance checklist before tagging a release.

The first device candidate uses the installed SH1107 profile at rotation 0 and serves one BLE client at a time. Its periodic USB serial status includes load-cell counts and battery ADC readings. The alternate display profiles and multi-client testing are follow-up work.

## First device check

The candidate was installed on the 4 MB Feather after verifying a full MicroPython backup. The first boot exposed an OLED timeout at the one-tick deadline, so the transfer timeout was increased to three ticks. The corrected build passed flash verification for the bootloader, partition table and application. Startup completed tare, reported 0.00 g and advertised over BLE. The scale owner confirmed the OLED was on.

The OLED and Bluefy agreed on two 100 g reference measurements, which settled at 99.65 g and 99.60 g with the inherited calibration. The reading returned close to zero when the weight was removed. Taring with the weight in place and lifting it produced matching negative readings. Stable raw-count differences from the reference tests put the new factor at 1950.6 counts/g. This is a single-point calibration for the installed load cell. The calibrated build passed flash verification and tared to 0.00 g. With Bluefy connected and the 100 g reference in place, the scale owner confirmed the reading settled to 100.00 g after a few seconds.

The serial capture showed a single Bluefy connection for more than three minutes with ongoing weight notifications. The scale owner then confirmed left-button sleep, right-button wake with an empty platform, and Bluefy reconnection. These checks used USB power. Sleep current and battery voltage accuracy still require bench measurements.

The follow-up OLED calibration code has host checks for button timing, no-sample and saturated inputs, incorrect loads, and repeated weighing. The application was flashed over USB after verifying a backup of the previous application. Flash verification passed and startup serial logs confirmed 0.00 g with the OLED responding. Device acceptance requires running the guided capture and cancel paths, checking the ADC page, and verifying that a saved factor persists after restarting and that Bluefy reconnects after exit.

The clean build embeds ESP-IDF `5.5.6.261115` and produces the same partition table as the previous build. The SDK update was flashed over USB after verifying a rollback backup of the active flash regions. Read-back verification passed for the bootloader, partition table and application. The scale booted on 5.5.6, reported 0.00 g with the OLED responding, and loaded the same saved calibration factor as before the update. Sustained Bluefy updates and deep sleep and wake still need regression checks on 5.5.6.

The weighing-screen update was flashed after verifying a new rollback backup. The application and partition table passed read-back verification. The scale restarted at 0.00 g and loaded the saved calibration. A host framebuffer check covered the Bluetooth indicator states, button hints and all five battery bars. The new indicator behavior still needs a Bluefy check on the scale.

## Responsive weighing and BLE timing

Normal weighing now uses an alpha-beta filter that tracks grams and grams per second at the actual sample interval. The starting settings are 300 ms for tracking and 600 ms for velocity decay. A change of at least 1 g from the estimate takes effect in one sample. Smaller changes follow the measured trend, with a guard against predicting past the latest reading at cutoff. Tare clears the trend. After sensor recovery the first usable frame seeds the filter using the retained tare. Calibration and stability checks still use raw readings.

Both the OLED and BLE use the same 0.05 g rounded result. BLE sends fresh readings up to 20 times per second, keeping only the latest pending measurement. A quiet scale can send the same rounded value on consecutive frames. The OLED still refreshes at about 10 Hz.

### Checks on the scale

1. Connect Bluefy and watch the 115200 baud serial log during normal weighing. Divide `hx_frames` by `window_ms / 1000` to estimate the effective sample rate. At 10 samples/s expect about 50 frames and 50 notification requests per five seconds. With faster input expect at most about 100 requests per five seconds.
2. Compare `gap_ms` (minimum and maximum spacing between NimBLE update requests within the window) with `oled_max_us` (longest display flush). Fewer than two requests give `0..0`. The log cannot measure phone delivery times.
3. After five seconds at rest, add a single bean, weigh an 18 g dose, then weigh the grounds. Check response in both directions, return to zero and repeatability with the 100 g reference.
4. Record a shot in Bluefy. Check first drops, steady flow, cutoff, final drips and negative weight on cup removal. Compare the OLED and phone. Confirm tare, calibration exit, disconnect/reconnect and sensor fault recovery without a false zero. These checks require hardware.

## Beanconqueror compatibility

Beanconqueror v8.8.2 [selects a driver by name](https://github.com/graphefruit/beanconqueror/blob/v8.8.2/src/services/coffeeBluetoothDevices/coffee-bluetooth-devices.service.ts#L753-L766).
Its [Python driver](https://github.com/graphefruit/beanconqueror/blob/v8.8.2/src/classes/devices/diyPythonCoffeeScale.ts) subscribes to 1815/2A59 and reads a signed 16-bit value. Its [Rust driver](https://github.com/graphefruit/beanconqueror/blob/v8.8.2/src/classes/devices/diyRustCoffeeScale.ts) subscribes to 181D/2A9D and reads signed 32-bit big-endian hundredths. Both ignore subscription errors. A BLE connection alone can therefore look successful. The [brew graph warning](https://github.com/graphefruit/beanconqueror/blob/v8.8.2/src/components/brews/brew-brewing-graph/brew-brewing-graph.component.ts#L2823-L2866) is shared across devices. The Acaia wording does not identify the selected driver.

The GAP and advertising names now both use `coffee-scale`. The browser decoder linked above accepts this name. The DIY driver offers neither remote tare nor a timer.

On the iPhone, record the installed app version, remove the old scale selection and scan again. Select `coffee-scale`. After empty startup tare, verify the tile updates in a brew, compare a 100 g load with the OLED, tare locally and remove the load to check negative values. Reconnect and repeat. With Beanconqueror disconnected, verify Bluefy weight and battery separately. If the warning persists, check the discovered name and capture 181D/2A9D notifications with a BLE inspector in a separate session (100.00 g is `00 00 27 10`). The firmware supports one client.
