# Changelog

Firmware milestones for the TTGO T8. Device checks and user reports are identified where recorded.

## 0.6.3 · Reliability (hardware verification pending)

- A scan timeout no longer disables future checks when discovery has stopped. Late scan callbacks cannot change the next operation. [USB diagnostics](docs/DEVELOPMENT.md#ble-diagnostics-on-hardware) capture raw data on request, and a capture failure leaves a valid reading intact.
- [OTA confirmation](docs/OTA.md#how-updates-work) waits for BLE synchronization. Pending updates also require the HTTPS service and a locally started Wi-Fi station. Batteries and the access point can be out of range.
- During a connection retry, the dashboard keeps the previous completed check. A failed check still retains the last good reading.
- A bad [capacity setting](docs/ANALYTICS.md#capacity-and-measurement-limits) hides time to full for that pack. An unreadable [check interval](docs/SETUP.md#add-and-monitor-batteries) falls back to five minutes. The dashboard explains how to repair each setting.
- The T8 build, nine native suites, 66 Python tests, simulator and Edge fixtures passed locally. The BLE and OTA failure cases used simulated SDK calls. No deployment or physical recovery test has been performed for this version.

## 0.6.2 · 2026-12-11

- Battery details show signed power from voltage and current in the same reading. Charging current is green and discharging current red in both themes. Idle, stale, and offline values stay neutral.
- The firmware build, eight native suites, and browser fixtures passed. [Build details](docs/archive/RESUME-2026-12-11.md#latest-062-power-and-detail-current-colors-ready-for-ota) are recorded. Deployment of 0.6.2 is unconfirmed. The last confirmed version on the T8 is 0.6.1.

## 0.6.1 · 2026-12-11

- Cards show current followed by the estimate to full or empty. Details keep voltage and explain how idle time counts in the discharge session. The offline status uses a single indicator with help text.
- Added the selected winged-puppy favicon. The alternate and selected designs are in the [favicon gallery](design/favicon-options/index.html).
- The user confirmed OTA worked and reported that mDNS and NTP worked after router configuration changes. A read-only HTTP check confirmed the version, assets, favicon, and retention of four registrations and a ten-minute interval.

## 0.6.0 · 2026-12-10

- Added RAM-only battery analytics with a 24-hour charge chart, recorded minimum and timing, discharge-session duration, and estimates to full or empty.
- Added configurable mDNS hostname, NTP, and nominal battery capacity. See [analytics and settings](docs/ANALYTICS.md).
- USB deployment and four real refreshes passed, along with settings persistence, time conversion with a temporary NTP override, and bounded TLS/BLE/HTTP coexistence checks.

## 0.5.0 · 2026-12-10

- Added saved automatic checks with a five-minute default, a 1–60 minute range, and Off. Cards show next-check timing, and details show the last check’s outcome and last good sample.
- Hardware checks covered restart persistence and repeated automatic battery reads. The user accepted periodic monitoring after roughly 24 hours of use with no issues noticed.

## 0.4.0 · 2026-12-09

- Added authenticated HTTPS firmware updates and diagnostics with a rollback-enabled bootloader. The user confirmed a real HTTPS upload and successful boot. See the [OTA guide](docs/OTA.md).
- Embedded the user-accepted compact web interface. The dependency-free Node.js simulator supports UI development without a board.

## 0.3.0–0.3.2 · 2026-11-14

- Added USB Wi-Fi setup, a persistent registry for up to ten packs, and an embedded web monitor with scanning, registration, refresh, details, rename, and removal.
- Verified Wi-Fi recovery, registry persistence through restart and power loss, and standalone iPhone Safari use with two real batteries. Browser fixtures covered five and ten entries.
- Fixed HTTP handling of rejected oversized requests in 0.3.2, then passed the device HTTP checker.

## 0.2.x · 2026-10

- Added BLE discovery and read-only Redodo telemetry. In 0.2.1, battery-initiated MTU negotiation worked and four batteries were read. App comparisons supported SOC and voltage at the app’s displayed precision, and a known-discharge check confirmed negative current.

## 0.1.0 · 2026-10-17

- Established pinned ESP-IDF builds, Windows USB flashing, the dual-slot layout, and serial diagnostics. Hardware smoke checks passed before and after physically reconnecting USB.

See the [verification log](docs/NOTES.md) and [dated handoff](docs/archive/RESUME-2026-12-11.md) for build identities, test details, and local artifact references.
