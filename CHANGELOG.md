# Changelog

Firmware milestones for the TTGO T8. Device checks and user reports are identified where recorded.

## 0.6.7 · Dashboard diagnostics

- Open [Settings → Diagnostics](docs/SETUP.md#check-device-health) for a timestamped snapshot of firmware, uptime, reset reason, heap, Bluetooth health and failed state builds. The last cleanup fault stays visible after recovery.
- The [read-only endpoint](docs/API.md#device-diagnostics) runs on demand. Routine dashboard polling, automatic checks and saved settings are unchanged.
- [Local validation](docs/VERIFICATION.md#dashboard-diagnostics-on-067) passed with unchanged static RAM and full-state response costs. The user flashed the T8 and reported that the diagnostics looked good and worked in initial use.

## 0.6.6 · Dashboard consistency and USB diagnostics

- A delayed dashboard request can no longer override a newer result. Accepted actions survive a failed reload. Cards and open details use their own reading ages and update estimates and colors as data becomes stale.
- USB diagnostics check command acceptance, operation, index and ping before reporting completion. The OTA helper checks the board, opposite slot, version, digest and boot confirmation.
- Separated monitor storage, JSON output, BLE discovery and diagnostic formatting. The saved registry format, serial protocol and dashboard API are unchanged.
- [Local integration checks](docs/VERIFICATION.md#integration-baseline) passed. The short and [72-hour T8 recordings](docs/VERIFICATION.md#four-pack-monitoring) confirmed the deployed image. All 35 periods of failed readings ended in recovery.

## 0.6.5 · BLE cleanup recovery

- Battery details show signed power below the charge chart. **Settings** groups automatic checks and a [confirmed device restart](docs/SETUP.md#restart-the-monitor).
- A delayed disconnect callback can no longer block monitoring permanently when NimBLE already confirms the link is gone. If cleanup remains uncertain, Batdog blocks new BLE work and rechecks on the next scheduled or manual request.
- The dashboard explains how to retry. The [recorder](docs/DEVELOPMENT.md#read-only-hardware-run) captures failed operations, retries and the last cleanup stage without battery identifiers.
- The [72-hour T8 run](docs/VERIFICATION.md#four-pack-monitoring) completed without another cleanup fault. Recovery from a cleanup fault has [simulation coverage](docs/VERIFICATION.md#ble-cleanup-and-retries).

## 0.6.4 · Resource validation

- Dashboard responses use 1 KiB buffers and preserve the full battery, operation and discovery lists. Failed response construction now returns HTTP 503 without sending partial JSON.
- [Read-only monitoring](docs/DEVELOPMENT.md#resource-and-stability-checks) records concurrent HTTP and HTTPS requests. Authenticated and serial status include task stack headroom and state response measurements.
- The [host fixture](docs/archive/DEVELOPMENT-LOG-2026.md#2026-12-15---http-resource-validation) showed lower peak response allocations. [Extended hardware monitoring](docs/VERIFICATION.md#four-pack-monitoring) exposed a BLE cleanup fault that blocked further reads.

## 0.6.3 · Reliability

- A scan timeout no longer disables future checks when discovery has stopped. Late scan callbacks cannot change the next operation. [USB diagnostics](docs/DEVELOPMENT.md#ble-diagnostics-on-hardware) capture raw data on request, and a capture failure leaves a valid reading intact.
- [OTA confirmation](docs/OTA.md#how-updates-work) waits for BLE synchronization. Pending updates also require the HTTPS service and a locally started Wi-Fi station. Batteries and the access point can be out of range.
- During a connection retry, the dashboard keeps the previous completed check. A failed check still retains the last good reading.
- A bad [capacity setting](docs/ANALYTICS.md#capacity-and-measurement-limits) hides time to full for that pack. An unreadable [check interval](docs/SETUP.md#add-and-monitor-batteries) falls back to five minutes. The dashboard explains how to repair each setting.
- The user [confirmed the OTA boot](docs/VERIFICATION.md#installation-and-updates) and reported roughly a day of stable operation.

## 0.6.2 · 2026-12-11

- Battery details show signed power from voltage and current in the same reading. Charging current is green and discharging current red in both themes. Idle, stale, and offline values stay neutral.
- The firmware build, eight native suites, and browser fixtures passed. [Build details](docs/archive/DEVELOPMENT-LOG-2026.md#2026-12-11---power-and-detail-current-colors-prepared-as-062) are recorded. Deployment of 0.6.2 is unconfirmed.

## 0.6.1 · 2026-12-11

- Cards show current followed by the estimate to full or empty. Details keep voltage and explain how idle time counts in the discharge session. The offline status uses a single indicator with help text.
- Added the selected winged-puppy favicon. The alternate and selected designs are in the [favicon gallery](docs/design/favicon-options/index.html).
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

See [verification results](docs/VERIFICATION.md) for deployments, measurements and test limitations. The [development log](docs/archive/DEVELOPMENT-LOG-2026.md) contains the original investigations and local artifact references.
