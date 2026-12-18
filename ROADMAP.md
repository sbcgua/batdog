# Roadmap

Continue on the TTGO T8. Batdog already supports local battery monitoring, automatic checks, analytics, and authenticated updates on this board. See the [changelog](CHANGELOG.md) for implementation and verification milestones.

## Phase 0 · Documentation (complete)

The [README](README.md) covers everyday use and the demo. The [setup guide](docs/SETUP.md) and [development guide](docs/DEVELOPMENT.md) cover installation and diagnostics. The [original plan](docs/PLAN.md) and [verification log](docs/NOTES.md) preserve design decisions and hardware evidence.

## Phase 1 · Reliability

The five reliability changes are implemented in [0.6.3](CHANGELOG.md#063--reliability). The user confirmed a successful OTA boot on the T8. The remaining hardware checks cover recovery.

- With USB recovery available, verify failed-startup rollback and interrupted-update recovery. Check that an unavailable battery or access point does not trigger rollback.
- On the T8, verify that a cancelled scan can be followed by another scan and read. Compare an explicit USB capture with routine monitoring, and check the dashboard during a retry and after a final failure.
- Verify that repairing an interval or capacity warning survives restart and leaves other batteries and settings intact.

## Phase 2 · Resource and stability validation

The [local 0.6.4 checks](docs/NOTES.md#2026-12-15---http-resource-validation) cover a full registry and histories, allocation failures, simulated mixed availability and browser recovery. The [15-minute T8 run](docs/NOTES.md#2026-12-15---dashboard-reloads-and-battery-recovery) covered four packs, 24 operations and four candidates. Two periods of failed reads showed retained samples and recovery.

- Repeat the [interrupted T8 run](docs/NOTES.md#2026-12-18---automatic-monitoring-on-064) after deploying 0.6.5. Use the updated recorder for 72 hours at 30-second intervals. Verify that reachable packs keep updating when one pack drops out and that failed reads retain prior samples. If cleanup blocks monitoring, check for recovery on a later scheduled read and record the cleanup stage.
- Investigate the 2,136-byte minimum from the long run separately from BLE recovery. The [USB comparison](docs/NOTES.md#2026-12-15---usb-heap-comparison-on-064) found no new heap minimum during normal dashboard and BLE work. [Authenticated status alone](docs/NOTES.md#2026-12-15---authenticated-status-and-paired-polling) left the minimum at 17,552 bytes. Paired polling lowered it to 15,212 bytes. Compare everyday use with repeated combined load, including up to ten batteries and 32 candidates where available.
- Compare heap, largest free block, task stack headroom, response times, failed state builds and observed resets under concurrent HTTP, BLE and authenticated HTTPS activity.
- Isolate the connection failures during repeated dashboard reloads. Compare timed reloads with quiet periods during [paired polling](docs/DEVELOPMENT.md#read-only-hardware-run). Correlate server accept and TLS errors over [USB serial](docs/DEVELOPMENT.md#usb-serial) with the recorder before changing socket limits.
- Complete hardware checks for positive charging and current magnitude. Keep unverified capacity, health, temperature, and flag meanings explicit while gathering comparisons.

## Phase 3 · Maintainability

- Establish formatting, static analysis, and CI around existing host, native, and simulator checks. Expand coverage for BLE lifecycle edge cases.
- Introduce typed internal results. Separate monitor persistence and serialization, reduce lock scope, and encapsulate per-battery runtime state. Separate BLE discovery and diagnostics from connection lifecycle.
- Consolidate browser freshness and error state derivation. Correlate serial BLE diagnostics with their operation.
- Document architecture, task ownership, locking, startup/recovery, resource budgets, and the current HTTP API and Redodo protocol.

## Phase 4 · Future ports

- Define board-specific build and configuration boundaries, and test persisted-format compatibility across migration and rollback.
- Revisit additional boards when needed. Candidates include M5Stamp C3, an as-yet-unspecified LILYGO T-Display, and the optional Stamp Pico. Validate each chosen target independently.

MQTT and Home Assistant remain deferred.
