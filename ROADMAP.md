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

The [72-hour T8 run on 0.6.5](docs/NOTES.md#2026-12-21---four-pack-monitoring-on-065) completed with four packs. All 72 observed periods of failed checks ended in recovery. The [earlier cleanup fault](docs/NOTES.md#2026-12-18---automatic-monitoring-on-064) did not recur. If it returns, capture the cleanup stage and check for recovery on the next scheduled read before restarting.

- Compare ordinary monitoring with paired HTTP and HTTPS polling under similar BLE load. The reported minimum reached 2,136 bytes on 0.6.4, 8,956 on 0.6.5 and [2,004 on 0.6.6](docs/NOTES.md#heap-pressure-during-paired-polling). Use the [USB comparison](docs/NOTES.md#2026-12-15---usb-heap-comparison-on-064) as a baseline. Check heap, largest free block, stack headroom, response times, failed state builds and resets with up to ten batteries and 32 candidates where available.
- Isolate the connection failures during repeated dashboard reloads. Compare timed reloads with quiet periods during [paired polling](docs/DEVELOPMENT.md#read-only-hardware-run). Correlate server accept and TLS errors over [USB serial](docs/DEVELOPMENT.md#usb-serial) with the recorder before changing socket limits.
- Complete hardware checks for positive charging and current magnitude. Keep unverified capacity, health, temperature, and flag meanings explicit while gathering comparisons.

## Phase 3 · Maintainability

The [Phase 3 plan](AUDIT-v2.md) breaks this work into independently verifiable increments. The [development checks](docs/DEVELOPMENT.md#local-development-checks) and [CI jobs](docs/DEVELOPMENT.md#continuous-integration) cover formatting, static analysis and regression tests. The [firmware architecture](docs/ARCHITECTURE.md), [dashboard API](docs/API.md) and [Redodo protocol](docs/PROTOCOL.md) describe the behavior to preserve during refactoring.

Phase 3 implementation passed [local integration checks on 0.6.6](docs/NOTES.md#2026-12-23---phase-37-integration-on-066). The [short T8 run](docs/NOTES.md#2026-12-23---short-t8-run-on-066) confirmed the deployed image and four successful last checks throughout.

- Verify hosted CI for the integrated revision. Record any outstanding [manual acceptance checks](docs/DEVELOPMENT.md#t8-acceptance-after-an-update), including saved settings, dashboard recovery with details open and repeated USB reads.
- [Extended monitoring on 0.6.6](docs/NOTES.md#2026-12-27---four-pack-monitoring-on-066) completed with no observed restarts, cleanup faults or lost readings. Follow up on transient heap pressure under Phase 2.

## Phase 4 · Future ports

- Follow the [porting checklist](docs/PORTING.md) for build boundaries, USB recovery, image compatibility, persisted formats and rollback.
- Revisit additional boards when needed. Candidates include M5Stamp C3, an as-yet-unspecified LILYGO T-Display, and the optional Stamp Pico. Validate each chosen target independently.

MQTT and Home Assistant remain deferred.
