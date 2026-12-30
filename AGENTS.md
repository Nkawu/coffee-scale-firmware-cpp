# Repository guidance

- Maintain the ESP32 C++ firmware for the EzSBC Feather. The merged MicroPython release is the behavior reference. Use the source revisions and hardware profile in `docs/migration-plan.md` when adapting upstream code.
- Keep board wiring in `include/scale/board.hpp`. Keep ESP-IDF calls at the hardware boundary and test protocol, measurement, and state transitions on the host.
- Preserve the 0.05 g measurement grid across profiles. A bad sensor reading must never be published as a valid zero.
- Keep HX711 clock frames under a single owner. Use bounded readiness and bus operations, defer hardware work from callbacks, and preserve tare across fault recovery.
- Preserve left-button sleep, right-button wake, and the GPIO13 RTC hold. Verify sleep and wake on an ESP32 before changing those paths for release.
- Preserve MIT attribution and note source revisions when importing code or assets.

## BLE profiles and Goccia

- Keep `ezsbc_feather` as the default. Preserve the coffee-scale service UUIDs, signed 32-bit weight format and battery byte. Keep Decent-specific behavior behind `SCALE_DECENT`.
- For `ezsbc_decent`, follow `docs/decent-scale.md` and the Goccia iOS repository's `docs/FIRMWARE_REQUIREMENTS.md`. Preserve Beanconqueror compatibility and the existing web app services. Keep FFF0, writes with response on 36F5, FFF4 notifications, separate activation and subscription handling, signed 0.1 g reports at up to 10 Hz, battery, heartbeat, display, tare and timer controls.
- Reuse `include/scale/button.hpp` and `src/main.cpp`. While weighing, send one standard seven-byte AA event per applicable tap to the subscriber. Left is square (02). Right is circle (01). Suppress brewing events during calibration, diagnostics, wake and hold release.
- Follow the [Decent API](https://decentespresso.com/docs/decentscale_api) for connected taps. Drop taps without an FFF4 subscriber while connected. Only a disconnected right tap tares locally. Keep left hold (1 s) for sleep and right hold (2 s) for calibration and diagnostics.
- Goccia sends one standard tare (`03 0F 00 00 00 01 0D`) for an accepted circle tap or on-screen TARE. Support every one-byte counter and Beanconqueror’s FD variant. Ignore repeats within 400 ms and requests during an ongoing tare. Clear a stopped timer on accepted tare.
- Acknowledge an accepted remote tare once on FFF4 with `03 0F counter 00 00 FE XOR` on the first fresh valid weight after the three-sample tare. Discard pending acknowledgements on unsubscribe. Clear all session state and queued commands on disconnect or session reset.
- Goccia owns shot state, flow detection and timing decisions. TARE never arms a shot. Each START requires a fresh confirmed tare and a current weight within ±0.1 g and below the first-drop threshold, even after acknowledgement. START never tares automatically.
- Use standard commands only. In First drop mode, TARE while waiting cancels arming. Goccia suppresses tare during measured pre-infusion, extraction and stop confirmation. Other clients decide their own tare policy. Do not add a firmware tare lock or private time correction.
- The phone starts the OLED extraction timer at first drop in both modes. The OLED stops on receipt of the stop command, about two seconds after the phone’s final time for an automatic stop. Manual stop is immediate.

## Verification and flashing

- For code changes, run the README host tests, `pio run -e ezsbc_feather`, `pio run -e ezsbc_decent` and `git diff --check`. Cover button frames and checksums, connected taps without a subscriber, malformed and repeated commands, tare counters, acknowledgement timing and session reset in host tests.
- Report host, build and device results separately. Use the hardware checklist in `docs/decent-scale.md` for Goccia, Beanconqueror and the web app. Identify pending hardware checks and deferred features explicitly.
- Before flashing, verify the target board and port, obtain authorization for a native image, and keep a verified private rollback backup. Also check that the platform is empty for startup tare. Keep device backups, credentials, generated firmware images and local paths out of commits.
