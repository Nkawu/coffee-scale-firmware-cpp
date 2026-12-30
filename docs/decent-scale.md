# Decent Scale test firmware

Build the opt-in **original Decent Scale BLE profile** with `pio run -e ezsbc_decent`. The default `ezsbc_feather` environment keeps the 32-bit coffee-scale profile. Use that build for the finest displayed weight increments in the app. Choose Decent for remote tare and timer control. No ADC replacement is required for either profile.

## Evidence and scope

| Feature | [Original API](https://decentespresso.com/docs/decentscale_api) | [Half Decent guide](https://decentespresso.com/docs/programmers_guide_to_the_half_decent_scale) |
| --- | --- | --- |
| Transport | Binary BLE commands and notifications | Compatible BLE commands, plus hex strings over USB and Wi-Fi |
| Weight | Signed big-endian tenths of a gram, nominal 10 Hz. Seven bytes on v1.0/1.1, ten with uptime from v1.2 | Shows the compatible seven-byte weight frame |
| Connection | Write LED on or tare to activate, subscribe for weight | Adds a five-second heartbeat timeout with a legacy opt-out via the sixth LED or tare byte |
| Controls | Display, tare, timer, button events and status | Adds calibration, menus, reset, Wi-Fi updates, voltage query and other controls |

[Beanconqueror v8.8.2](https://github.com/graphefruit/beanconqueror/blob/v8.8.2/src/classes/devices/decentScale.ts) and [develop at 0c0e164](https://github.com/graphefruit/beanconqueror/blob/0c0e164312c8a07c63d0463a19754bf2f89cb487/src/classes/devices/decentScale.ts) use the same Decent driver. It decodes both lengths from offsets 2–3, disregards timestamps and sends a heartbeat every two seconds. Use the seven-byte format first. It avoids uncertainty in the original guide's ten-byte checksum description. Accept heartbeats without imposing a timeout. The additional Half Decent features give no benefit to this app's driver.

## Swift app and physical controls

In `ezsbc_decent`, subscribe to FFF4 and enable weight and timer display using the standard LED command. During weighing, each debounced tap generates one notification independently of the weight interval. The firmware never replays taps after a subscription change or reconnect.

| Tap | FFF4 bytes (hex) | Result |
| --- | --- | --- |
| Left, square | `03 AA 02 01 00 00 AA` | The phone decides whether to start or stop. The tap itself neither tares nor starts the OLED timer. |
| Right, circle | `03 AA 01 01 00 00 A9` | The connected client decides whether to send a standard tare. |

A disconnected right tap tares locally. While connected, drop unsubscribed taps and leave both taps to the subscribed app. Beanconqueror v8.8.2 users should tare on screen. Holds remain reserved for sleep (left, one second) and calibration or diagnostics (right, two seconds).

Accept standard 0F tare counters and Beanconqueror’s FD variant. Coalesce repeats within 400 ms and ignore requests during tare. Clear a stopped timer on accepted tare. On the first fresh valid weight after the three-sample tare, notify the subscriber with `03 0F counter 00 00 FE XOR`. Discard pending acknowledgements on unsubscribe or disconnect.

Goccia ignores circle taps and disables on-screen tare during measured pre-infusion, extraction and low-flow confirmation. Other clients may still request tare. Goccia reports the start of confirmed low flow (e.g. 25 s). The OLED stops on receipt of standard stop about two seconds later (27 s). Manual stop is immediate. No private commands are required.

### Device checks

1. Capture FFF4 while tapping both buttons separately. Check one frame per tap, none on hold release, wake, calibration cancel, capture, confirmation or diagnostics. Check sleep, wake and disconnected tare.
2. Verify physical and on-screen tare separately using a known load and one serial tare completion per action. Neither should arm a shot. Check that START requires a separate confirmed tare near zero and does not change the offset.
3. Test First drop cancellation by tare while waiting and separate Pre-infusion timing. Verify OLED start at first drop, ignored right taps during active timing and confirmation, brief flow recovery, the expected two-second difference on auto-stop, immediate manual stop and fresh tare for the next shot.
4. Disconnect mid-shot. Check immediate standalone tare, cleared timer and no stale commands after reconnect. Recheck Beanconqueror below and the web app on `ezsbc_feather`.

## Testing with Beanconqueror

1. Start with an empty platform. Disconnect other BLE clients. Remove the old selection in Beanconqueror and scan for **Decent Scale**. The device uses the same radio address across builds. If iOS shows an old name, check the advertised FFF0 service and refresh the connection.
2. Open a brew and confirm the weight tile follows the OLED to the nearest tenth. LED on with timer enabled replaces the lower left hint with elapsed minutes and seconds. The left button still controls sleep. Start, stop and reset the timer from the app.
3. Add 100 g, tare from the app, then remove the load. Verify approximately −100 g on both displays. Remote tare shares the three-sample local tare path. Requests within 400 ms of the first accepted tare or during an ongoing tare are ignored.
4. Disconnect and reconnect. The timer and display flags reset at disconnect. Check Bluefy in a separate session. At 115200 baud, `Decent subscription 1` confirms subscription, and `decent_weight_queued` counts successfully queued weight packets per diagnostic window. These counters do not establish phone delivery.

This experimental profile accepts unauthenticated local BLE control of tare, timer and display fields. Use it around trusted clients. It supports grams, accepts heartbeat without requiring it, and omits remote power-off, button emulation, ounces, remote calibration and Half Decent extensions. Display flags hide the weight or timer field while keeping hardware status visible.

## Design and acceptance checklist

1. **Select the profile at build time.** Add a PlatformIO environment inheriting the Feather settings. Keep the default name, services and battery byte intact. In the opt-in build use the GAP and advertised name `Decent Scale` (driver checks a case-insensitive Decent prefix). Advertise FFF0, support writes with response on 36F5 and notifications with CCCD on FFF4. Retain 181D/2A9D and 180F/2A19 for browser discovery and reads. Check the advertising size and iOS service caching across builds. Keep one client.
2. **Host-test a portable codec.** Start from valid signed hundredths on the existing 0.05 g grid. Round only the Decent packet to tenths, proposing symmetric nearest with ties away from zero. Check signed 16-bit limits before narrowing. Suppress overflow and invalid samples. Emit model 03, CE for stable or CA for moving from the existing stability signal, two big-endian weight bytes, two zero change bytes and XOR of the preceding six. Stable +100 g is `03 CE 03 E8 00 00 26`. Test negative, zero, half steps, both range edges and faults.
3. **Track activation and subscription separately in src/ble.cpp.** Beanconqueror writes LED on twice before subscribing. Accept either order, enable the stream only after both, and clear session state and queued commands on disconnect/reset. Pace fresh Decent samples at up to 10 Hz independently of the default 20 Hz ceiling. Preserve fault disconnect, calibration pause and retained tare. Keep BLE callbacks bounded. Validate length, model, opcode, fields and XOR before queuing commands. Reject malformed and unsupported writes, including power, calibration and reset.
4. **Process commands in the main task.** Recognize heartbeat `03 0A 03 FF FF 00 0A` separately from display control. Implement display flags and status with measured battery data. Handle 0F tare including the app's FD marker and changing counter. The app repeats commands 200 ms apart and increments the tare counter each time. Coalesce the pair by time and pending state, test counter wrap and genuine subsequent requests. Reuse the local tare path only during valid weighing. Never synthesize zero. Add a monotonic timer for 0B start (03), stop (00) and reset (02), with idempotent repeats. Preserve both buttons and RTC hold. Defer button event emulation unless it corresponds to a real action.
5. **Verify both builds.** Replay the driver's write sequences in host tests, including unsubscribed, stale command, queue-full, fault and reconnect cases. Run the README tests, both PlatformIO builds and whitespace checks. Before any device install confirm the board, port, authorization, verified private rollback and empty platform. On iOS check fresh discovery, notifications through a brew, timer repeats, a single physical tare per request, negative loads and reconnect. Beanconqueror sets its own weight to zero immediately on tare, so verify on the OLED and wire too. Test Bluefy separately, sensor loss/recovery, calibration, sleep and wake on the ESP32.

## What the ADC changes

The [HX711 datasheet](https://cdn.sparkfun.com/assets/b/f/5/a/e/hx711F_EN.pdf) lists nominal rates with the internal oscillator of 10 samples per second (100 ms per conversion) or 80 (12.5 ms). Pin 15 RATE selects low or high respectively. Faster conversion can reduce latency but raises input noise. The [board profile](../include/scale/board.hpp) wires DT to GPIO14 and SCK to GPIO13. Gain 64 is independent of rate. The single-VCC breakout description does not identify the RATE connection.

Measure first. On the timing-enabled build, inspect several 115200 baud serial windows in normal weighing. Compute `1000 * hx_frames / window_ms`. About 50 frames in five seconds means about 10 effective SPS. 400 would mean 80, but loop delays and OLED transfers can reduce the observed rate. The counter measures consumed samples. Verify the RATE strap against the exact breakout schematic or measure DOUT readiness if uncertain. BLE request counts cannot identify the strap. Avoid changing jumpers based on photos of other modules.

The [NAU7802](https://www.sparkfun.com/sparkfun-qwiic-scale-nau7802.html) is an alternative load-cell converter using I²C. Replacing the HX711 would require wiring, a new bounded driver, calibration and sleep/recovery tests. Consider this only after measuring response, drift and noise with the existing converter. Neither Decent guide requires a specific ADC.
