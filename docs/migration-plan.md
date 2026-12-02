# MicroPython to C++ migration

Use the final MicroPython release as the reference for the installed scale. Build a native ESP-IDF C++ application through PlatformIO, with NimBLE for the existing browser protocol. Start with portable measurement and state logic, then add one peripheral at a time. First flash the complete candidate after its build, fault checks and rollback procedure are ready.

| Source | Revision and role |
| --- | --- |
| Nkawu MicroPython | [`c8ca691`](https://github.com/Nkawu/coffee-scale-firmware/commit/c8ca6912f3d1942b19178db824b525892642a7a6), merged PR #7. Hardware, user workflow, fault behavior and tests. |
| beeb Rust and browser | [`bc54428`](https://github.com/beeb/coffee-scale-app/tree/bc54428ad446d59156ffcab91395c8c61ca8b332), inspected upstream HEAD. Last Rust change [`6550dc7`](https://github.com/beeb/coffee-scale-app/commit/6550dc70a3503e0d58f4b8a15106c3a1675f95dd) pins ESP-IDF 5.5.4, updates dependencies and uses Rust edition 2024. |
| C++ toolchain | [PlatformIO Espressif32 6.13.0](https://github.com/platformio/platform-espressif32/releases/tag/v6.13.0) with ESP-IDF 5.5.3 as the pinned starting point. Rebuild and rerun sleep, ADC and BLE tests when changing that pin. |

## Hardware and behavior contract

| Function | Existing EzSBC scale |
| --- | --- |
| ESP32 | Classic ESP32 with EzSBC Feather wiring. PlatformIO's generic `esp32dev` target is a starting profile. Verify board revision, detected flash capacity and crystal before locking the release configuration. |
| HX711 | DOUT GPIO14, PD_SCK GPIO13, channel A gain 64, counts/gram 1957.728 as the existing scale's starting factor. Verify raw count sign and the factor with a known weight. |
| OLED | GME64128-11 SH1107, 128 × 64 landscape at 0x3C, SDA 23/SCL 22, rotation 0 on the installed panel. Retain 180-degree support and the legacy SSD1306 128 × 32 profile. |
| Buttons | GPIO15 right tare/wake, GPIO27 left sleep, active high with pull-down. Sleep hold about one second, wake on GPIO15 via EXT0. |
| Battery | GPIO2 enables 2:1 divider, GPIO35 ADC1. Samsung ICR18650-26J estimated from voltage. Preserve independent ADC and charge-curve calibration and the 30-second refresh. |

Publish signed big-endian 32-bit hundredths of a gram on 0x181D / 0x2A9D (read and notify). Keep the `mpy-coffee` name, the 0.05 g rounding grid, and the readable one-byte battery percentage at 0x180F / 0x2A19. Keep the current approximately 100 ms publication schedule initially. Validate values before rounding and encoding, with no legacy 0x1815 service or fabricated zero. The hosted browser has its own recording behavior. Test actual Bluefy connections in addition to unit tests. [Browser decoder](https://github.com/beeb/coffee-scale-app/blob/bc54428ad446d59156ffcab91395c8c61ca8b332/src/lib/bt.svelte.ts)

## Rust updates to carry forward

| Rust behavior | C++ decision |
| --- | --- |
| Ten-sample startup stability check | Adapt it with a real elapsed-time bound. The starter gate samples across at least 900 ms, accepts a 0.10 g window and times out after five seconds even without samples. Tune with actual data. On timeout withhold weight and let the existing recovery/tare workflow continue. A stable platform still needs to be empty at startup. |
| Resets the full Kalman filter on tare | Reset estimate and covariance after successful tare, using the existing filter and tuning initially. Compare the step response against Python before changing the filter model. |
| On-screen raw readings and ADC millivolts | Add an explicit USB-serial diagnostic mode showing raw counts, offset, ADC counts, calibrated ADC-pin mV, cell mV and estimate. Provide an OLED diagnostic view with a clear exit in a follow-up. Preserve both button actions and keep production weight unavailable during diagnostics. |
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

The starter's `app_main()` prints its build identity and expected profile. Neither GPIO nor radios are initialized there. It is a build smoke target, with later milestones responsible for integrating the portable logic and providing a complete operating scale.
