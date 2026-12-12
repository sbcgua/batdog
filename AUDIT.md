# Batdog — Architecture and code quality audit

I reviewed the current **0.6.2** source, starting with the README and its referenced documentation, then examined the firmware, web application, simulator, deployment tools and tests.

**Overall assessment: 7.5/10.** This is a well-engineered embedded project for its current scope. The fundamental architecture is sound, resource constraints have been considered throughout, and the testing effort is unusually thorough for a project of this size.

I would continue developing it incrementally. A rewrite would provide little benefit.

The main areas that need attention are **failure recovery, memory pressure, separation of responsibilities and maintainability as features accumulate.**

## 1. Quality assessment

| Area | Rating | Assessment |
|---|---:|---|
| Overall architecture | 8/10 | Appropriate for the hardware and intended scale |
| Domain logic | 8.5/10 | Good separation from ESP-IDF |
| BLE implementation | 6.5/10 | Comprehensive but complex and difficult to test |
| Persistence | 7/10 | Conservative writes, limited recovery mechanisms |
| Memory management | 7/10 | Good fixed-size storage, expensive JSON generation |
| Web application | 7/10 | Lightweight and functional, growing state complexity |
| OTA implementation | 8/10 | Thoughtful design with some recovery gaps |
| Testing | 8.5/10 | Excellent breadth, weaker coverage of hardware interactions |
| Build tooling | 8/10 | Reproducible, although increasingly complicated |
| Code readability | 6.5/10 | Dense formatting and excessive responsibilities in several files |
| Documentation | 7/10 | Extensive evidence, increasingly difficult navigation |

These are qualitative engineering judgments based on the code and documented requirements.

## 2. Current architecture

The implemented architecture closely follows the original design in [PLAN.md](docs/PLAN.md).

```text
              Browser
                 │
             HTTP server
                 │
 USB console ── Monitor service ───────── NVS
                 │
             Monitor core
          ┌──────┼──────────┐
          │      │          │
       Registry  Cache   Analytics
          │
       Job scheduler
          │
       BLE worker
          │
       NimBLE transport
          │
       Redodo decoder
          │
       Batteries

 Supporting services
 ├── Wi-Fi connection management
 ├── mDNS and NTP
 └── Authenticated HTTPS OTA
```

The key architectural decisions are appropriate.

- One BLE worker serializes battery operations.
- HTTP requests operate on cached telemetry.
- Scheduled and manual refreshes share the same queue.
- Configuration persists independently of telemetry.
- Analytics use bounded RAM.
- Monotonic time drives scheduling and durations.
- The browser handles visualization.
- Firmware and web assets are deployed together.

These choices provide a good foundation for a standalone ESP32 appliance.

## 3. What is particularly well implemented

### SDK-independent domain logic

[monitor_core.cpp](main/monitor_core.cpp), [battery_analytics.hpp](main/battery_analytics.hpp) and [redodo_protocol.cpp](main/redodo_protocol.cpp) are the strongest parts of the project.

They isolate important behavior from ESP-IDF, enabling native tests without physical hardware.

The protocol decoder is especially good. It handles fragmented notifications, malformed frames, checksum verification, resynchronization and plausibility checks.

I would preserve this approach throughout future development.

### Predictable resource consumption

The project consistently uses fixed-size containers and explicit limits.

| Resource | Limit |
|---|---:|
| Registered batteries | 10 |
| Operation history | 24 |
| Discovered devices | 32 |
| Protocol frame | 259 bytes |
| SOC history | 144 slots per battery |
| Analytics object | 240 bytes maximum |
| HTTP JSON request | 512 bytes |
| OTA streaming buffer | 1 KiB |

The compact SOC history representation is a particularly sensible solution.

### Scheduling and telemetry retention

The monitoring policy handles several easily overlooked cases correctly.

- Duplicate refresh requests share work.
- Failed reads preserve the previous successful sample.
- Retry delays allow other batteries to proceed.
- Disabling monitoring preserves explicit manual requests.
- Delayed scheduling avoids catch-up bursts.
- Battery removal shifts associated analytics and cache state together.

### Testing philosophy

The project has native policy tests, SDK-adapter tests, Python tooling tests, simulator tests, browser fixtures and documented hardware verification.

I independently ran the Python suite.

**65 tests passed, zero failures.**

The distinction in the documentation between synthetic verification, hardware evidence and user-reported acceptance is also good engineering practice.

---

# 4. Findings, ordered by priority

## High priority

### H1. BLE scan cancellation can unnecessarily disable monitoring until reboot

[main/battery_ble.cpp:394–397](main/battery_ble.cpp#L394)

When a scan times out, the implementation calls `ble_gap_disc_cancel()` and then waits for another completion event.

The cancellation return value is ignored.

NimBLE specifies that successful cancellation means discovery has already stopped. Its implementation resets discovery state without requiring another completion callback. I checked this against the project's retained SDK header and the [Espressif NimBLE implementation](https://raw.githubusercontent.com/espressif/esp-nimble/nimble-1.6.0-idf/nimble/host/src/ble_gap.c).

Consequently, a successfully cancelled scan can still result in the firmware setting its permanent `faulted` flag.

Subsequent BLE operations are rejected until reboot.

**Impact:** A recoverable scan timeout can disable the entire battery monitoring service.

**Recommendation:** Base cleanup decisions on cancellation results and actual discovery state. Reserve the permanent fault state for cases where cleanup genuinely cannot be established.

Add tests covering cancellation success, already-completed discovery, host reset and cancellation failure.

---

### H2. OTA can confirm a firmware image before BLE is operational

[main/main.cpp:154–179](main/main.cpp#L154)  
[main/battery_ble.cpp:348–357](main/battery_ble.cpp#L348)  
[main/ota_service.cpp:227–247](main/ota_service.cpp#L227)

The OTA health check currently considers BLE healthy when initialization returns successfully and no cleanup fault exists.

However, BLE initialization starts the NimBLE host asynchronously. Synchronization happens separately.

The synchronization callback can fail to establish the local BLE identity and return without marking the subsystem as faulted.

This creates a possible sequence:

1. Firmware boots successfully.
2. BLE initialization creates its tasks.
3. BLE host synchronization fails.
4. Five seconds pass.
5. OTA confirms the new firmware.
6. Battery operations subsequently fail with `ble_not_synced`.

The automatic startup rollback opportunity has already been consumed. The [ESP-IDF rollback documentation](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32/api-reference/system/ota.html) describes confirmation as the point at which the application is accepted as operational.

**Recommendation:** Introduce explicit subsystem readiness states and a bounded startup health check.

BLE host synchronization should be required. Battery availability, internet connectivity and successful NTP synchronization should remain optional.

---

### H3. HTTP response generation is the largest unverified memory risk

[main/monitor_service.cpp:268–320](main/monitor_service.cpp#L268)  
[main/web_server.cpp:23–32](main/web_server.cpp#L23)

The firmware carefully bounds persistent runtime structures, but HTTP responses are constructed through dynamically allocated cJSON trees.

Every `/api/state` response can include:

- Ten battery summaries.
- Twenty-four operation records.
- Thirty-two discovered candidates.
- Monitoring and device metadata.
- An additional serialized JSON buffer.

At maximum occupancy, this amounts to roughly **700 JSON nodes**, alongside allocated strings and serialization memory.

The documentation records a minimum free heap of **20,540 bytes** during a bounded four-battery TLS/BLE/HTTP coexistence test.

That is useful evidence, but it doesn't establish sufficient memory headroom for a fully populated registry and discovery history.

Additionally, most individual cJSON insertion results are unchecked. Allocation failures can produce incomplete responses even when the root object was successfully allocated.

**Recommendation:**

- Measure worst-case response memory consumption.
- Move discovery results and operation history into separate endpoints.
- Return only active or recently completed operations in routine polling.
- Consider bounded or streaming JSON serialization.
- Handle allocation failures consistently.

This is a significant scaling risk. I have not established that the current device actually exhausts its heap.

---

## Medium priority

### M1. One invalid capacity override can disable all monitoring

[main/monitor_service.cpp:213–240](main/monitor_service.cpp#L213)

During startup, failure to load a single battery's nominal capacity causes monitor initialization to fail.

The entire scheduler and registry mutation API then become unavailable.

This is disproportionate to the purpose of that setting, which only affects charging estimates.

There is also inconsistent behavior. The re-registration path already tolerates a capacity-loading failure and falls back to the default.

**Recommendation:** Isolate optional configuration failures. Continue monitoring healthy batteries, flag the affected capacity setting, and suppress unreliable estimates until repaired.

Apply a similar review to other optional settings.

### M2. Internal connection retries temporarily appear as completed failures

[main/monitor_core.cpp:202–215](main/monitor_core.cpp#L202)

The completion handler updates `attempted_ms` and the cached error before deciding whether to retry a failed connection.

During the retry window, the API can therefore report:

- A failed last check.
- A stale sample.
- A pending refresh.
- A hidden estimate.

The operation itself has not reached its final outcome.

This conflicts with the documented distinction between internal retries and completed checks.

**Recommendation:** Keep individual attempt state on the job. Update battery-level completion state once the job reaches its terminal result.

### M3. Diagnostic logging can cause otherwise successful reads to fail

[main/battery_ble.cpp:251–269](main/battery_ble.cpp#L251)  
[main/battery_ble.cpp:486–520](main/battery_ble.cpp#L486)

Routine monitoring still performs extensive development-oriented logging, including:

- Raw notification bytes.
- Complete hexadecimal frames.
- GATT discovery information.
- Full decoded telemetry.

Some of this happens inside the NimBLE callback while holding the receive mutex.

More importantly, failure to allocate diagnostic JSON can cause `query()` to return `out_of_memory`, even when a valid response has already been received or decoded.

This also conflicts with the explicit logging intention in [PLAN.md:249](docs/PLAN.md#L249).

**Recommendation:** Make raw BLE diagnostics opt-in, move expensive formatting outside callbacks, and allow successful telemetry processing to survive diagnostic failures.

### M4. The monitor service mutex protects too much work

[main/monitor_service.cpp](main/monitor_service.cpp)

The same mutex protects registry changes, analytics access, JSON construction, NVS writes and some serial formatting.

A relatively expensive HTTP snapshot or flash operation can delay:

- BLE completion processing.
- Other HTTP operations.
- Scheduling.
- Serial commands.

The current workload probably makes this acceptable, but the coupling will become more visible as functionality grows.

**Recommendation:** Gradually shorten critical sections. Capture bounded state under the lock and perform expensive serialization outside it, accounting for the ESP32 memory budget.

### M5. Serial BLE diagnostics lack operation correlation

[tools/device.py:180–214](tools/device.py#L180)  
[main/battery_ble.cpp:571–587](main/battery_ble.cpp#L571)

The serial capture helper associates incoming BLE events with its current command primarily through operation type.

Scheduled and web-triggered reads emit the same serial output.

The helper does not require a matching operation identifier or even establish that the requested operation was accepted before collecting results.

Consequently, overlapping background monitoring can contaminate diagnostic captures or produce misleading results.

**Recommendation:** Introduce operation identifiers or request tokens for serial BLE diagnostics, following the pattern already used by Wi-Fi provisioning.

### M6. Browser freshness handling is inconsistent during failures

[main/web/app.js:182–220](main/web/app.js#L182)  
[main/web/app.js:263–310](main/web/app.js#L263)  
[main/web/app.js:449–459](main/web/app.js#L449)

The browser recalculates reading age and card estimates every second. Other freshness-dependent visual state is applied during larger rendering operations.

If polling fails or an individual detail request fails, previously rendered activity, current styling and detail values can remain visible without fully reflecting their new freshness state.

There is also a distinction between a failed mutation and a successful mutation followed by a failed reload that the current UI does not consistently communicate.

**Recommendation:** Centralize the derivation of fresh, stale, offline, pending and failed presentation states. Treat mutation acknowledgement and subsequent synchronization as separate outcomes.

---

# 5. Architecture improvements

This is where I would invest most of the longer-term development effort.

## 5.1. Split the BLE implementation

[main/battery_ble.cpp](main/battery_ble.cpp) — 657 lines.

This is the most complicated file in the repository.

It currently owns:

- NimBLE initialization.
- Advertisement parsing.
- Device prioritization.
- Scanning.
- Connection lifecycle.
- GATT discovery.
- Notification handling.
- Frame assembly coordination.
- Cleanup.
- Worker management.
- Maintenance reservation.
- Diagnostic serialization.

The individual functions are reasonably understandable. The difficulty lies in understanding the relationships between their shared variables.

I would gradually extract these responsibilities.

| Component | Responsibility |
|---|---|
| BLE transport | NimBLE interaction and connection lifecycle |
| BLE discovery | Advertisement parsing and candidate selection |
| Battery reader | GATT workflow and status requests |
| BLE worker | Operation admission and execution |
| BLE diagnostics | Optional capture and serial formatting |

Keep the single-worker architecture. Introducing multiple simultaneous battery connections would greatly increase complexity without an established requirement.

## 5.2. Separate the monitor service responsibilities

[main/monitor_service.cpp](main/monitor_service.cpp) — 428 lines.

This file has become the application's central integration point. It currently contains business operations, persistence, synchronization, HTTP request interpretation, JSON serialization and console commands.

I would aim for something like:

```text
                  HTTP API
                     │
 Serial commands ────┤
                     ▼
              Monitor service
                │         │
                ▼         ▼
           Monitor core   Configuration storage
                │
                ▼
             BLE worker

        Response serialization
        consumes monitor snapshots
```

In particular, the monitor service should eventually be independent of cJSON and HTTP endpoint names.

An operation such as changing the monitoring interval should be a normal application-level operation that any interface can invoke.

This would benefit future display support, additional boards and any eventual integration with external monitoring systems.

## 5.3. Replace string-based internal error handling

Examples appear throughout [monitor_core.cpp](main/monitor_core.cpp), [monitor_service.cpp](main/monitor_service.cpp) and [web_server.cpp](main/web_server.cpp).

Internal decisions currently depend on strings such as:

- `"connect_failed"`
- `"error ble_busy"`
- `"ble accepted"`
- `"storage_failed"`

The HTTP layer also classifies errors through string prefixes and substring matching.

This creates fragile dependencies between otherwise unrelated modules.

**Recommendation:** Introduce typed internal result codes, with explicit conversions to HTTP statuses, serial messages and JSON error identifiers.

Keep existing external error strings stable for compatibility.

## 5.4. Improve encapsulation of the domain model

[main/monitor_core.hpp:53–89](main/monitor_core.hpp#L53)

`Store` publicly exposes most of its internal state.

```text
config
cache
analytics
nominal_ah
jobs
discovered
interval_minutes
```

The current implementation relies on callers remembering how these structures relate to one another.

For example, removing a battery requires coordinating multiple parallel arrays.

This has been handled correctly so far, but each additional per-battery feature introduces another opportunity for state misalignment.

**Recommendation:** Group per-battery runtime state together and expose narrower accessors.

Keep the persisted registry representation separate so that changing runtime structures does not break existing saved configurations.

## 5.5. Make persisted formats explicit

The registry, network settings and Wi-Fi credentials use binary representations derived from C++ structures.

Version checking and validation are already present, which is good.

However, storage compatibility still depends on structure sizes, alignment, field order and compiler representation.

Before supporting additional boards, I would introduce:

- Explicit storage-format definitions.
- Compile-time layout assertions.
- Historical configuration fixtures.
- Migration tests.
- Defined behavior for incompatible versions.
- Rollback compatibility checks.

There is no immediate reason to replace NVS.

---

# 6. Code style and readability

This is one of the easiest areas to improve.

Several modules use a very compressed writing style. Multiple assignments, validation checks, control-flow statements and returns frequently share one line.

The most affected files are:

- [monitor_core.cpp](main/monitor_core.cpp)
- [monitor_service.cpp](main/monitor_service.cpp)
- [ota_service.cpp](main/ota_service.cpp)
- [network_services.cpp](main/network_services.cpp)
- [battery_analytics.hpp](main/battery_analytics.hpp)

The code is relatively small, but the density increases the effort required to review subtle state transitions.

I would establish a repository-wide formatting convention using:

| Language | Suggested tooling |
|---|---|
| C++ | clang-format |
| C++ static analysis | clang-tidy, selectively configured |
| Python | Ruff |
| JavaScript | ESLint and Prettier |

I would also establish conventions for:

- One meaningful operation per line.
- Explicit braces for nontrivial conditionals.
- Named constants for timing policies.
- Consistent error handling.
- Comments documenting ownership and invariants.
- Consistent naming of durations and units.

There is no need to adopt a large framework or introduce extensive object-oriented abstractions.

---

# 7. Testing improvements

The existing testing foundation is strong. The main opportunity is to test interactions between components.

| Priority | Missing or insufficient coverage |
|---|---|
| High | BLE cancellation, timeout and late callbacks |
| High | OTA confirmation with partially initialized subsystems |
| High | Maximum-size HTTP responses under memory pressure |
| High | Sustained operation with mixed successful and failed reads |
| Medium | Wi-Fi firmware state-machine transitions |
| Medium | Corrupt optional settings and partial recovery |
| Medium | Real captured protocol regression fixtures |
| Medium | Simulator versus firmware API consistency |
| Medium | Browser polling failures and overlapping requests |
| Medium | Storage compatibility between firmware versions |

### BLE is the biggest testing blind spot

There is extensive testing around the BLE implementation, but the transport implementation itself has comparatively little automated coverage.

The monitor tests substitute the BLE interface. The protocol tests exercise decoding independently.

That leaves the asynchronous transport lifecycle between them insufficiently covered.

I would make this the first target for additional native tests.

### The simulator duplicates business logic

[tools/dev_server.mjs](tools/dev_server.mjs) and [tools/analytics.mjs](tools/analytics.mjs) reproduce substantial parts of the firmware's behavior.

This is understandable and currently useful. It creates a long-term risk of the simulator drifting from the device.

I would introduce shared behavioral fixtures that both implementations must satisfy, particularly for scheduling, battery lifecycle, freshness and analytics.

### Add continuous integration

I found no tracked CI workflow.

The project would benefit from automatically running:

- Python host tests.
- Native C++ tests.
- Simulator tests.
- Formatting checks.
- Firmware compilation.
- Firmware size checks.

Hardware-dependent validation should remain a separate acceptance process.

---

# 8. Documentation and project organization

The documentation contains a lot of valuable context. Its biggest problem is accumulated history.

The README combines current instructions, historical milestones, hardware observations, implementation decisions, outstanding tasks and development-session handoffs.

For example, its final paragraph still describes Wi-Fi, web UI, OTA and periodic monitoring as future work, despite their completion.

Similar status information is repeated across README, RESUME, PLAN, NOTES and feature-specific documents.

I would reorganize it approximately as follows:

```text
README.md
CHANGELOG.md

docs/
  ARCHITECTURE.md
  SETUP.md
  DEVELOPMENT.md
  API.md
  PROTOCOL.md
  OTA.md
  ANALYTICS.md
  TESTING.md
  ROADMAP.md

  history/
    NOTES.md
    ...
```

The README should be the shortest route to understanding and operating the project.

A dedicated architecture document would be particularly valuable now, covering:

- Task ownership.
- Concurrency and locking.
- Battery operation lifecycle.
- Persistence formats.
- Startup and recovery.
- Memory budgets.
- Module dependencies.

Preserve the historical verification evidence separately.

---

# 9. Recommended development roadmap

If I were maintaining this project, I would prioritize the following work.

### Phase 1 — Reliability

1. Correct BLE cancellation and cleanup handling.
2. Strengthen OTA startup readiness checks.
3. Decouple diagnostic logging from successful telemetry.
4. Correct transient failure reporting during retries.
5. Isolate invalid optional settings.

### Phase 2 — Resource validation

1. Exercise the full ten-battery registry.
2. Populate operation and discovery history.
3. Measure heap, largest free block and task stack headroom.
4. Test concurrent HTTP, BLE and HTTPS activity.
5. Perform a measured multi-day stability run with unavailable batteries.

### Phase 3 — Maintainability

1. Establish formatting and static analysis.
2. Introduce typed internal errors.
3. Extract persistence and serialization from the monitor service.
4. Separate BLE diagnostics and discovery.
5. Improve store encapsulation.
6. Establish CI.

### Phase 4 — Future extensibility

1. Formalize the HTTP API contract.
2. Introduce board-specific configuration boundaries.
3. Establish persistent-format compatibility tests.
4. Resume additional hardware support when needed.

I would keep MQTT and Home Assistant postponed, consistent with the current project decision.

---

# 10. What I would leave alone

Several things are already appropriate for this project.

- ESP-IDF and C++.
- The single BLE worker.
- Fixed-size domain storage.
- The ten-battery design target.
- RAM-only analytics.
- The dependency-free web UI.
- The dependency-free simulator.
- Embedded web assets.
- HTTP polling.
- NVS configuration storage.
- Separate authenticated OTA service.
- The existing partition layout.

I see little justification for introducing React, a database, WebSockets, a dependency injection framework, a broker or a substantially more complicated runtime architecture at this stage.

## Final verdict

Batdog has moved beyond a proof of concept. It is a functional, thoughtfully designed embedded application with a credible architecture and a strong verification culture.

Its primary weakness is that successive feature increments have accumulated responsibilities in a few central modules. The next improvements should focus on making failure behavior predictable and reducing the amount of code that must be understood together.

**I would dedicate the next development increment to reliability and code quality before adding substantial new functionality.**

The two most important areas are BLE lifecycle recovery and OTA startup validation. The most important architectural improvement is separating transport, persistence, application logic and serialization.

---

**Audit scope:** I reviewed the source and documentation, checked relevant SDK behavior, and ran all 65 Python host tests successfully. I did not rebuild the firmware, rerun native or browser suites, contact the physical device or perform hardware stress testing. Hardware conclusions rely on the existing recorded evidence.

**No code, documentation or configuration was changed. The Git working tree remains clean.**
