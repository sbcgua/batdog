# Batdog maintainability plan

Agreed on 2026-12-22 after reviewing 0.6.5 at `a5ad2e2`. This is the
Phase 3 implementation plan. The [original audit](AUDIT.md) describes 0.6.2.
Use the [roadmap](ROADMAP.md) for priorities and the [verification log](docs/NOTES.md)
for dated evidence.

**Checkpoint · 2026-12-23.** 3.1 passed [locally and on GitHub](docs/NOTES.md#hosted-windows-path-failure-and-ci-split).
3.2 documented the [firmware architecture](docs/ARCHITECTURE.md),
[dashboard API](docs/API.md) and [Redodo protocol](docs/PROTOCOL.md).
3.3 introduced [typed results](docs/ARCHITECTURE.md#where-errors-are-handled)
for BLE admission, retry decisions and monitor actions. The
[local checks and T8 build](docs/NOTES.md#2026-12-22---phase-33-typed-internal-results)
passed. 3.4.1 moved registry, interval and capacity persistence into
[monitor storage](main/monitor_storage.cpp) after testing independent version 1
fixtures against the original implementation. [Local verification](docs/NOTES.md#2026-12-22---phase-341-monitor-persistence)
passed with unchanged HTTP memory use and a 1,317,840-byte T8 image.

3.4.2 moved POST routing, JSON request fields and acknowledgement formatting
into the HTTP server. The [monitor operations](main/monitor_service.hpp) own
lookup and mutation under the lock. [Local checks](docs/NOTES.md#2026-12-22---phase-342-monitor-operations)
passed with unchanged HTTP memory use and a 1,318,144-byte T8 image.
3.4.3 extracted [state, detail and serial JSON](main/monitor_json.cpp).
[Local checks](docs/NOTES.md#2026-12-22---phase-343-monitor-serialization)
confirmed matching synthetic responses, unchanged memory measurements
and a 1,318,096-byte T8 image.

3.4.4 grouped the cache, analytics and nominal capacity in one
[runtime record](main/monitor_core.hpp) per battery. The
[regression checks](docs/NOTES.md#2026-12-22---phase-344-per-battery-runtime-state)
cover removal during scheduled work, failed saves and re-registration.
The store remains 14,120 bytes and the saved registry remains 1,140 bytes.

3.4.5 moved USB capacity replies outside the mutex. The
[lock review and local checks](docs/NOTES.md#2026-12-22---phase-345-monitor-lock-scope)
support keeping serialization and persistence under the existing lock.
Both increments produced 1,318,000-byte T8 images with unchanged HTTP memory use.

Phase 3.4 is complete locally. Hosted CI and hardware checks remain unverified
for 3.3 through 3.4.5.

3.5.1 [reproduced two dashboard defects](docs/NOTES.md#2026-12-22---phase-351-browser-request-fixtures)
in Edge with the production dashboard unchanged.
3.5.2 fixed both defects and replaced their expectations with
[regression checks](docs/NOTES.md#2026-12-23---phase-352-request-ordering-and-acknowledgements).
3.5.3 aligned card and detail freshness, estimates and colors using each
response's receipt time. [Local verification](docs/NOTES.md#2026-12-23---phase-353-card-and-detail-presentation)
passed with a 1,319,888-byte T8 image and unchanged HTTP memory measurements.
Hosted CI and hardware validation remain unverified for 3.5.

3.6.1a–c passed [local discovery, GATT and late callback checks](docs/NOTES.md#2026-12-23---phase-361-ble-regression-coverage).
3.6.2 extracted the [discovery table](main/battery_discovery.hpp).
[Local checks](docs/NOTES.md#2026-12-23---phase-362-discovery) passed.
3.6.3 extracted [USB formatting](main/battery_diagnostics.cpp) and
[verified the output](docs/NOTES.md#2026-12-23---phase-363-ble-diagnostics).
3.6.4 tightened [USB response matching](docs/DEVELOPMENT.md#ble-diagnostics-on-hardware)
without changing the firmware protocol. [Local verification](docs/NOTES.md#2026-12-23---phase-364-usb-correlation)
passed with a 1,319,952-byte T8 image and unchanged HTTP memory use.
Phase 3.6 is complete locally. Hosted CI and hardware remain unverified.

3.7.1 aligned host and firmware version checks and tightened [OTA confirmation](docs/OTA.md#upload-an-update).
The 14 Python OTA tests and both native OTA suites passed. The existing 0.6.5
image passed offline validation.

3.7.2 shared the T8 identity across the firmware status reports and the USB
and OTA helpers. The builder checks both generated targets. All 54 targeted
Python tests, ten native suites and the SSH build passed with an unchanged
1,319,952-byte application size.

3.7.3 corrected scan generation timing in the browser fixture. Edge passed
the rescan and registration cases and replayed four pairs of responses from
the native HTTP handlers through retry, failure and recovery.

3.7.4 documented [porting assumptions](docs/PORTING.md) and the
[T8 acceptance plan](docs/DEVELOPMENT.md#t8-acceptance-after-an-update).
Historical documentation cleanup is a separate [next-session task](docs/DOCS-CLEANUP.md).

3.7.5 completed [local integration verification](docs/NOTES.md#2026-12-23---phase-37-integration-on-066)
on 0.6.6. The [short T8 test](docs/NOTES.md#2026-12-23---short-t8-run-on-066)
confirmed the deployed image with 150 successful paired polls. The
[72-hour run](docs/NOTES.md#2026-12-27---four-pack-monitoring-on-066)
showed recovery in all 35 periods of failed checks. The reported heap minimum
of 2,004 bytes warrants follow-up. Hosted CI verification remains open. Obtain explicit approval
before device actions.
Use the [development guide](docs/DEVELOPMENT.md#local-development-checks) for commands.

## Starting point

Phases 0 and 1 are complete. Phase 2 met its main objectives. The
[72-hour T8 test](docs/NOTES.md#2026-12-21---four-pack-monitoring-on-065)
covered four packs and 8,633 paired polls. There were four transport failures,
no observed restarts, cleanup faults, failed state builds or lost cached
readings. Every observed period of failed checks ended in recovery. The
minimum reported heap was 8,956 bytes. Actual cleanup fault recovery remains
verified only in simulation. The remaining hardware checks stay on the roadmap.

Preserve the SDK-independent core, single BLE worker, bounded storage, ten-pack
limit, RAM analytics, NVS, HTTP polling, embedded dependency-free dashboard
and separate authenticated OTA service. Leave TLS, sockets, task stacks,
retry timings and partition layout alone unless new measurements warrant a change.
MQTT and Home Assistant remain deferred.

## Increments

### 3.1 Engineering baseline and automation

- Establish repeatable local Windows and SSH/`wslc` checks. Reuse the pinned
  ESP-IDF image for GitHub Actions. Run the Python suite including Windows
  wrappers, Node simulator, native suites and T8 build. Report image size.
  Keep Edge smoke checks local initially. No deployment credentials or hardware.
- Extract the ten native suites into one data-driven runner usable independently
  in the SDK environment. Keep the current compiler flags, pinned cJSON,
  real handler tests, simulated 72-hour exercise and failure propagation.
- Pin development-only clang-format, Ruff, Prettier and ESLint. Start with
  focused static checks, including clang-tidy on portable code. Separate
  mechanical formatting from behavior changes. Prefer readable control flow,
  meaningful statements on separate lines, explicit units and ownership comments.
- Verify a clean local baseline before refactoring. Record hosted CI results
  separately once the workflow has actually run.

### 3.2 Architecture and API documentation

- Write `docs/ARCHITECTURE.md` covering dependencies, task and callback
  ownership, lock boundaries, job lifecycle, retries, startup, recovery,
  persistence, resource limits and target assumptions.
- Write `docs/API.md` from the actual dashboard handlers and tests. Include
  request limits, acknowledgement versus completion, statuses, stable errors,
  state and details, freshness, discovery generation, restart exclusion,
  synthetic examples and simulator differences. Link to [OTA](docs/OTA.md).
- Write `docs/PROTOCOL.md` from the Redodo decoder and recorded observations.
  Distinguish confirmed from provisional interpretations. Verify examples and
  links, then keep the guides current through each change.

### 3.3 Typed internal results

Replace comparisons of serial replies in BLE admission, the connection retry
decision and HTTP error classification with small domain-specific result codes.
Keep diagnostic text where it carries no policy. Test busy deferral, attempt
counts, retry eligibility, terminal errors, public JSON and serial strings,
HTTP statuses and allocation failures. Preserve every external contract.

### 3.4 Monitor service

1. Extract registry, interval and per-identity capacity storage. Add independent
   synthetic byte fixtures and layout checks before moving code. Preserve NVS
   namespaces, keys, version, validation, repair behavior and write frequency.
2. Move route and cJSON interpretation into the HTTP adapter. Expose application
   operations independent of HTTP. Preserve acknowledgement allocation before
   mutation and atomic persistence.
3. Extract serialization. Account for analytics expiration during reads. Keep
   coherent snapshots, 1 KiB blocks, all-or-error construction and unlocked
   transmission. Retain the 24 KiB tracked response budget in the full fixture.
4. Group cache, analytics and nominal capacity per battery. Keep the persisted
   registry separate. Test removal, shifting, re-registration and pending jobs.
5. Move safe parsing and output out of the mutex. Measure contention before
   changing consistency boundaries or allocating another snapshot.

### 3.5 Browser consistency

1. Add [delayed and failed request fixtures](tests/web_smoke.mjs) for an
   obsolete failed poll and an accepted scan followed by a failed reload.
2. Separate acknowledgement from synchronization and ignore obsolete responses.
   Preserve genuine failures and recovery without repeating accepted actions.
3. Derive pending, failed, stale and offline presentation consistently for cards
   and details using their respective receipt times. Test recovery, colors,
   estimates, focus and restart behavior. Share selected API fixtures with the
   simulator without simulating radio timing or adding runtime dependencies.

### 3.6 BLE and diagnostics

Cover duplicate advertisements, scan responses, address type and byte order,
candidate replacement at capacity, incomplete GATT profiles, write modes and
late callbacks with reused handles. Then extract discovery and diagnostic
formatting separately. Preserve the 0.6.5 lifecycle, worker-owned buffers,
callback synchronization, generation retirement, cleanup and maintenance
exclusion. Scheduled reads already skip raw captures. Improve USB matching of
acceptance, operation, index and ping while allowing early completion. Consider
request tokens only if ambiguity remains.

### 3.7 Integration and future ports

Run all regression suites, inspect application size and compare memory budgets.
Document board assumptions in the console, build target, flash layout, USB
helper and both OTA image validators. Consolidate duplicate board identity
where useful. Preserve strict target checks. Actual M5Stamp C3 configuration,
console choice, migration and rollback tests, builds and hardware acceptance
belong to Phase 4. Plan a separately approved short T8 acceptance run and
extended monitoring after firmware integration, particularly after BLE changes.

## Resuming work

Read [AGENTS.md](AGENTS.md), this plan, the roadmap and the latest relevant
verification notes. Inspect the Git status and both diffs. Preserve existing
work. Use small, independently tested increments and selective independent
review for concurrency and storage changes. Keep build and simulated results
separate from physical observations. Do not flash, upload, restart the device,
stage or commit without explicit approval.

At each checkpoint record what passed, what remains unverified and the next
increment. The initial local baseline was ten native suites, 82 Python tests,
the Node simulator, Edge smoke tests and a 1,316,112-byte T8 application.
The deployed reference and latest 72-hour hardware baseline are 0.6.6.
