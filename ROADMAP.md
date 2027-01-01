# Roadmap

Check [dashboard diagnostics](docs/SETUP.md#check-device-health) on the TTGO T8
before using its everyday measurements as a baseline for the M5Stamp C3.
See the [changelog](CHANGELOG.md) for releases and [verification](docs/VERIFICATION.md)
for the evidence behind these priorities.

## Next priorities

### T8 diagnostics acceptance

After an approved update, compare the snapshot with USB or authenticated status
on the same boot. Record ordinary monitoring with four packs before starting
an external recorder. Check uptime, minimum heap, largest block, Bluetooth
health and failed state builds after normal use. Keep optional stack and
build-time measurements in the [existing tools](docs/DEVELOPMENT.md#read-only-hardware-run).

### Phase 4 · M5Stamp C3

Follow the [porting checklist](docs/PORTING.md). Establish USB recovery, isolate
target-specific builds and verify image rejection, persistence and rollback.
Compare ordinary and concurrent workloads against the T8 before claiming support.

## Outstanding hardware validation

### Reliability and recovery

- Complete any unobserved [T8 acceptance checks](docs/DEVELOPMENT.md#t8-acceptance-after-an-update),
  including saved settings, dashboard recovery with details open and repeated
  USB reads. Compare explicit USB capture with routine monitoring.
- Verify a fresh scan and read after scan cancellation. If a cleanup fault
  recurs, record the stage and check for recovery on the next request before
  restarting. [Cleanup recovery](docs/VERIFICATION.md#ble-cleanup-and-retries)
  has only been exercised in simulation.
- Reserve failed-startup rollback, interrupted updates and corrupt-setting tests
  for an approved session with USB recovery. Check that unreachable batteries
  or Wi-Fi do not trigger rollback. Verify interval and capacity repairs survive
  restart without changing other settings or registrations.

### Resource and stability

**Defer deeper heap investigation for four packs.** The [2,004-byte reported minimum](docs/VERIFICATION.md#heap-and-stack-headroom) occurred during paired
polling. Daily medians remained stable and no state build failed. Revisit if
ordinary use shows repeated lows, allocation failures or instability, or before
substantially increasing load. If allocation failure tracking becomes useful,
review callback safety and overhead first.

- Compare normal use with [paired polling](docs/DEVELOPMENT.md#read-only-hardware-run)
  under similar BLE activity. Track heap, largest block, stack headroom,
  response times, state failures and resets. Check up to ten batteries and
  32 candidates on hardware when available.
- If connection failures become disruptive, compare timed dashboard reloads
  with quiet periods. Correlate [USB logs](docs/DEVELOPMENT.md#usb-serial)
  with HTTP and TLS failures before changing socket limits.

### Battery protocol

Verify positive charging current and current magnitude against a known load
or reference. Check capacity, health, temperature slots, cycle count and flags
before relying on their [provisional meanings](docs/PROTOCOL.md#measurement-confidence).

## Engineering follow-up

Confirm [all three hosted CI jobs](docs/DEVELOPMENT.md#continuous-integration)
for the integrated firmware revision. The recorded hosted result covers an
earlier baseline.

## Deferred features

- Revisit Home Assistant or MQTT when there is a concrete consumer. A client
  can poll [cached state](docs/API.md#read-monitor-state) by stable battery ID.
  A future publisher should distinguish gateway availability from battery
  freshness and keep broker outages from blocking monitoring.
- Revisit LILYGO T-Display once a specific model and use case are selected.
  Stamp Pico remains optional. Validate each board independently.
