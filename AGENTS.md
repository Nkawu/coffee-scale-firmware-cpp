# Repository guidance

- Maintain the ESP32 C++ firmware for the EzSBC Feather. The merged MicroPython release is the behavior reference. Use the source revisions and hardware profile in `docs/migration-plan.md` when adapting upstream code.
- Keep board wiring in `include/scale/board.hpp`. Keep ESP-IDF calls at the hardware boundary and test protocol, measurement, and state transitions on the host.
- Preserve the existing BLE service UUIDs, signed 32-bit weight format, 0.05 g measurement grid, and battery byte. A bad sensor reading must never be published as a valid zero.
- Keep HX711 clock frames under a single owner. Use bounded readiness and bus operations, defer hardware work from callbacks, and preserve tare across fault recovery.
- Preserve left-button sleep, right-button wake, and the GPIO13 RTC hold. Verify sleep and wake on an ESP32 before changing those paths for release.
- For code changes, run the host tests and the PlatformIO compile from the README plus `git diff --check`. Document what requires hardware confirmation.
- Before flashing, verify the target board and port, obtain authorization for a native image, and keep a verified private rollback backup. Also check that the platform is empty for startup tare. Keep device backups, credentials, generated firmware images and local paths out of commits.
- Preserve MIT attribution and note source revisions when importing code or assets.
