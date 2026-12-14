# Roadmap

Continue on the TTGO T8. Batdog already supports local battery monitoring, automatic checks, analytics, and authenticated updates on this board. See the [changelog](CHANGELOG.md) for implementation and verification milestones.

## Phase 0 · Documentation (complete)

The [README](README.md) covers everyday use and the demo. The [setup guide](docs/SETUP.md) and [development guide](docs/DEVELOPMENT.md) cover installation and diagnostics. The [original plan](docs/PLAN.md) and [verification log](docs/NOTES.md) preserve design decisions and hardware evidence.

## Phase 1 · Reliability

The five reliability changes are implemented in [0.6.3](CHANGELOG.md#063--reliability-hardware-verification-pending). Hardware verification remains open.

- With USB recovery available, verify a healthy OTA boot, failed-startup rollback and interrupted-update recovery. Check that an unavailable battery or access point does not trigger rollback.
- On the T8, verify that a cancelled scan can be followed by another scan and read. Compare an explicit USB capture with routine monitoring, and check the dashboard during a retry and after a final failure.
- Verify that repairing an interval or capacity warning survives restart and leaves other batteries and settings intact.

## Phase 2 · Resource and stability validation

- Exercise the full ten-battery registry with discovery and operation history at capacity. Measure worst-case HTTP response costs under concurrent HTTP, BLE, and authenticated HTTPS activity.
- Record free heap, minimum free heap, largest free block, task stack headroom, response times, and reset counts. Use the measurements to guide response size and allocation changes.
- Run an instrumented multi-day test with a mix of reachable and unavailable packs. Verify that final read failures retain the last good sample and surface correctly in HTTP and the browser.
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
