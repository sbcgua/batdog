# Firmware architecture

Batdog runs on the TTGO T8. The ESP32 schedules battery checks, keeps the
latest readings and serves the dashboard. Closing the browser leaves automatic
checks running. The board stays awake on standalone power. Local monitoring
needs neither a connected computer nor internet access. A dashboard GET reads
the cache. Only a scheduled check or an explicit request starts Bluetooth work.

For request and response formats, see the [dashboard API](API.md). For the
battery wire format, see the [Redodo protocol](PROTOCOL.md).

## Follow a refresh

```text
Browser ◄──► HTTP server ◄──► Monitor service ◄──► Store (jobs and cache)
                                ▲        │
                     completion │        │ main loop submits one job
                                │        ▼
USB diagnostics ◄──────────► BLE worker ◄──► NimBLE host ◄──► Battery
                                 │
                                 └──► Redodo decoder
```

1. The [HTTP server](../main/web_server.cpp) parses the request and reserves
   space for the acknowledgement before calling a
   [monitor operation](../main/monitor_service.hpp). The service looks up the
   battery and queues or shares a job under the same lock. The HTTP server
   formats the returned job ID after the service releases the lock.
2. The main loop calls `monitor_service::poll()`. With the worker free, the
   [store](../main/monitor_core.cpp) schedules due checks and selects the
   eligible queued job with the lowest ID. The service marks it running via
   `Store::next()`, copies the job under the monitor mutex and submits it
   after unlocking. If another caller took the worker, `defer()` puts the job
   back and reverses the attempt count.
3. The [BLE worker](../main/battery_ble.cpp) connects, discovers the GATT
   attributes, subscribes and requests status. NimBLE callbacks feed the frame
   assembler. The worker decodes the response and cleans up the link before
   reporting the result. The completion callback uses the job ID to update
   the store under the monitor mutex. The result reference expires on return.
4. A first `connect_failed` requeues that job for one second later. Other
   batteries can run in the meantime. The previous completed check remains
   visible. A terminal failure updates the attempt time and error while keeping
   the last good sample and its timestamp. Success replaces both sample and
   timestamp and updates [analytics](ANALYTICS.md).
5. The [browser](../main/web/app.js) keeps the POST acknowledgement separate
   from the reload. Polls and reloads share a sequence number so an older
   success or failure cannot overwrite a newer result. It requests the
   full history only for open details. With automatic checks off, the first
   page load can send a separate refresh for older readings.

Cards and open details use the same freshness and estimate rules. Each
response has its own browser receipt time. The one-second display timer adds
elapsed time to reported ages and subtracts it from the next-check countdown.
It updates text and colors in place, leaving the chart and focused controls
alone. A failed detail request hides the detail estimate while the card can
still show a fresh summary.

The scheduler uses monotonic time. An unread pack first becomes due five
seconds after boot. Later checks are due one interval after the last completed
attempt. A scheduled batch finishes before another starts. Turning checks off
cancels queued automatic jobs. Running jobs and queued jobs shared with an
explicit manual refresh survive.

## Where errors are handled

An HTTP acknowledgement, admission to the BLE worker and operation completion
are separate decisions. Each has its own result.

- The store and service return [`monitor::Error`](../main/monitor_error.hpp)
  for synchronous actions. The HTTP handler maps the code to a status and
  uses `error_name()` for the public identifier. A failed registry save during
  rename or removal returns HTTP 503. A failed save after an accepted registration
  appears later in the operation's `error` field.
- [`battery_ble::Admission`](../main/battery_ble.hpp) records whether the
  worker accepted a submission. Only `Busy` defers it. Other rejections
  finish the job with the same text USB receives, including the `error ` prefix.
- The worker reports [`battery::Error`](../main/battery_types.hpp) with a
  completion code and diagnostic text. The store retries only the first
  `ConnectFailed`. Failed disconnect cleanup replaces both the code and
  the diagnostic, so that attempt ends without a retry.

## Ownership and synchronization

| Execution context | Responsibility and boundary |
| --- | --- |
| [Main task](../main/main.cpp) | Services the watchdog, polls startup and restart decisions, schedules monitor work, manages naming and time services, and dispatches UART commands. |
| HTTP server task | Serves embedded assets and the dashboard API. The monitor mutex protects store access, registry writes and construction of state and detail responses. POST parsing, acknowledgement formatting and socket sends happen outside the mutex. |
| BLE worker | Accepts one operation at a time via a one-entry FreeRTOS queue. USB scans and indexed reads use this same worker directly and bypass the monitor job history. |
| NimBLE host | Delivers scan, connection, discovery and notification callbacks. A generation value rejects callbacks from retired operations. The callback mutex protects retirement and shared receive state. The worker waits for events outside this mutex. |
| [Wi-Fi event loop](../main/wifi_network.cpp) | Applies or restores credentials and processes station and IP events. A timer posts retries to the loop. A separate mutex protects pending configuration and the status snapshot. |
| [Network services](../main/network_services.cpp) in the main task | Polling manages mDNS and SNTP. The time callback publishes a clock offset under a short critical section. Wall time labels observations and never drives scheduling. |
| [HTTPS server task](../main/ota_service.cpp) | Handles authenticated OTA status and uploads. Uploads and dashboard restarts reserve the worker's atomic busy flag, excluding new BLE work. A failed upload releases the reservation. A scheduled reboot retains it. |

The [monitor service](../main/monitor_service.cpp) accepts typed arguments.
The HTTP server owns route matching and JSON request fields. A refresh-all request
holds the lock for the whole batch and returns up to ten copied job IDs.
They fit in the first 1 KiB response block. If the server cannot reserve that
block, it returns HTTP 503 before the operation can change state.

The service passes the store by reference to the [JSON serializer](../main/monitor_json.cpp)
while holding the mutex. The serializer builds dashboard state, battery
details and the two USB reports in [1 KiB blocks](../main/json_response.hpp).
Keeping serialization inside the lock gives a consistent view of jobs,
readings and analytics without a second copy of the store. Only the serialized
bytes leave the lock. A failed allocation discards all blocks before the caller
reports an error.

USB settings commands parse their arguments before acquiring the mutex.
For a capacity change, the service keeps identity lookup, the NVS write and
the live update together. It releases the lock before printing the reply.
The [state build timer](../main/web_server.cpp) includes waiting for the
mutex and constructing the response. It ends before the first socket send,
so it cannot isolate lock contention.

The HTTP server asks the serializer for [diagnostics](API.md#device-diagnostics)
directly. The request reads the heap, BLE flags and existing state failure
counter without accessing the store or taking its mutex. The flags can change
between reads. The snapshot fits in one response block and has no background
sampling task.

The worker owns one [discovery table](../main/battery_discovery.hpp). During
a scan, the current GAP callback [merges reports](../main/battery_discovery.cpp)
under the callback mutex. The table copies UUIDs out of NimBLE's temporary
fields. After retiring the scan generation, the worker can print USB indices
or publish a monitor snapshot. The monitor stores addresses in display order.
The discovery module converts them to and from NimBLE byte order.

Any new scan invalidates the previous USB indices, including a dashboard scan
or one that fails. Dashboard registration instead checks the last successful
monitor scan ID and the selected address and type.

During an indexed USB read, the worker lends a bounded trace to the receive
callback. It detaches the trace under the callback mutex before calling the
[serial formatter](../main/battery_diagnostics.cpp). A full trace drops only
diagnostic data. Monitor reads use the same frame assembler with capture
disabled. USB completion prints after cleanup and before the worker releases
its busy flag, even if optional diagnostic JSON could not be allocated.

Two distinctions matter during debugging.

- **Worker busy and job pending are separate.** The worker clears its busy
  flag before invoking the monitor callback. The store still prevents another
  monitor job from running until completion updates the current job.
- **Reading the cache can expire analytics.** Between scheduler ticks, a
  dashboard state read checks every pack for a long gap. A detail read checks
  only the selected pack. Crossing the gap limit pauses an active discharge
  session and clears the estimate even if response construction fails.
  USB status and capacity reports leave analytics unchanged.

## Startup and recovery

After UART setup and a flash-size check, the main task initializes BLE,
Wi-Fi, naming and time services, the monitor, HTTP and OTA in that order.
BLE host synchronization and Wi-Fi connection proceed asynchronously. USB
setup remains available on an unprovisioned board.

**Boot confirmation.** Starting five seconds after boot, the OTA service checks
initialization of BLE, Wi-Fi, the monitor, HTTP and OTA. BLE must synchronize
without a cleanup fault. A pending update also requires the enrolled HTTPS
server and a locally started Wi-Fi station. The startup deadline for BLE and
station readiness is 15 seconds from boot. A separate 15-second task watchdog
covers main-loop stalls. A failed health check on a pending image requests
rollback. Access point association, DHCP, mDNS, time sync and
battery reachability are independent of confirmation. See [OTA recovery](OTA.md#how-updates-work).

**BLE cleanup.** A delayed disconnect callback can arrive after NimBLE has
removed a connection. The worker checks the host connection table before
declaring a cleanup failure. If cleanup remains uncertain, it blocks new work.
On a later submission it checks synchronization, pending connection results,
active connection attempts, scanning and the old link before clearing the
fault. The last cleanup error remains available for diagnosis until reboot.
See [USB diagnostics](DEVELOPMENT.md#ble-diagnostics-on-hardware).

## What survives a restart

The [monitor core](../main/monitor_core.hpp) has no SDK dependency. The service
passes it a save callback from [monitor storage](../main/monitor_storage.cpp).
The core publishes a registry change only after the write and commit succeed.
Registration also requires a successful verification read.

Each saved entry has a matching `BatteryRuntime` slot in RAM for its cached
reading, last error, analytics and nominal capacity. After a removal succeeds,
the store shifts the remaining slots and resets the vacated slot. Jobs keep
the address and type captured when queued. Completion looks up the current
slot by that identity, so removing an earlier entry cannot redirect a pending
read. The scheduler tracks the batch by job ID.

Monitor storage owns NVS access for the registry, interval and capacity. It
uses the BLE address and type to look up capacity. The service owns locking,
defaults and repair warnings. It skips writes for unchanged intervals and
capacities unless repairing a warning. It compares capacities after rounding
to mAh.

| NVS namespace | Key and contents |
| --- | --- |
| `batdog_registry` | `config` holds the version 1 registry blob with count, addresses, address types and labels. `interval_min` is a separate unsigned 32-bit value. |
| `batdog_capacity` | `c` followed by the battery ID maps to an unsigned 32-bit value in mAh. Removing and re-adding the same identity restores its override. |
| `batdog_wifi` | `credentials` holds the versioned Wi-Fi credentials and lengths. |
| `batdog_network` | `settings` holds the versioned hostname and NTP choice. |
| `batdog_ota` | `identity` holds the [OTA identity](../main/ota_policy.hpp), including private key material. |

Registry, Wi-Fi and network settings blobs use C++ structure layouts. The
1,140-byte registry has two little-endian 32-bit fields (version and count),
ten 113-byte entries and two bytes of trailing padding. Compile-time checks
guard the layout on host and target. The [compatibility fixture](../tests/monitor_registry_fixture.hpp)
constructs synthetic bytes independently of the C++ types. Jobs, scan results,
samples, error history and analytics live only in RAM.

An invalid saved registry disables scheduling and monitor mutations while
preserving the data. A bad interval falls back to five minutes. A bad capacity
override disables time to full for that battery. The latter two warnings clear
after a successful repair.

## Resource limits and board assumptions

| Resource | T8 configuration |
| --- | --- |
| Store | 10 batteries, 24 job slots including history, 32 discovery entries |
| [Analytics](../main/battery_analytics.hpp) | At most 240 bytes per battery, including 144 ten-minute SOC slots |
| [Dashboard JSON](../main/json_response.hpp) | 512-byte request limit, 1 KiB response blocks. Construction must finish before transmission. |
| Server sockets | Five HTTP clients and one HTTPS client configured |
| Task stacks | Main and NimBLE host 6 KiB each, BLE worker 10 KiB, HTTP and HTTPS 8 KiB each |
| [Flash layout](../partitions.csv) | 4 MiB minimum, two application slots of `0x1e0000` bytes each, 1 KiB OTA transfer buffer |

The [host resource test](../tests/http_resources_test.cpp) limits tracked
response allocations to 24 KiB at full occupancy and 1 KiB per allocation.
The full history stays in [battery details](API.md#battery-details) so routine
polls carry only summary estimates. See the [measurement guide](DEVELOPMENT.md#resource-and-stability-checks)
and [verification record](VERIFICATION.md) for the host fixture, hardware
headroom and limits of the BLE recovery evidence.

The [network service](../main/network_services.cpp) advertises only the station's
HTTP endpoint. The [SDK defaults](../sdkconfig.defaults) reserve two interface
entries for the [pinned mDNS component](../dependencies.lock) because its
duplicate-interface check initializes both entries even in station-only mode.

The [board name](../main/board.hpp) appears in the boot banner, USB status and
authenticated OTA status. The [USB helper](../tools/device.py) and OTA client
share the expected name and build directory. The current build targets the
original ESP32, uses UART0 at 115200 8N1 and requires no PSRAM. See the
[porting checklist](PORTING.md) for target, flash and compatibility checks.
