# Roadmap

Continue on the TTGO T8. Batdog already supports local battery monitoring, automatic checks, analytics, and authenticated updates on this board. See the [changelog](CHANGELOG.md) for implementation and verification milestones.

## Phase 0 · Documentation (complete)

The [README](README.md) covers everyday use and the demo. The [setup guide](docs/SETUP.md) and [development guide](docs/DEVELOPMENT.md) cover installation and diagnostics. The [original plan](docs/PLAN.md) and [verification log](docs/NOTES.md) preserve design decisions and hardware evidence.

## Phase 1 · Reliability

- Make BLE scan cancellation recover when discovery has stopped. Reserve the persistent fault state for genuinely unconfirmed cleanup.
- Confirm an OTA boot only after a bounded startup check verifies required subsystems, including BLE readiness. Battery availability stays independent of firmware health. Verify failed startup and interrupted-update recovery on hardware.
- Allow telemetry reads to complete when diagnostic capture or formatting fails. Keep verbose BLE tracing opt-in.
- Keep retry-attempt details on the job. Publish a battery check failure only when the retryable operation reaches its final result.
- Isolate invalid optional settings. Continue reading healthy batteries and suppress affected estimates until the setting is repaired.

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
