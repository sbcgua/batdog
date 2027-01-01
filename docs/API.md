# Dashboard HTTP API

Batdog serves JSON on the dashboard origin, normally `http://batdog.local` on port 80. **Use a trusted LAN.** Anyone who can reach the dashboard can read battery identifiers, change settings and restart the monitor. Firmware uploads and authenticated status use the separate [HTTPS OTA service](OTA.md).

## Requests

Use the exact paths below without query parameters or trailing slashes. GETs return HTTP 200 on success. State and battery details use cached readings. No GET starts a Bluetooth read. Responses use `Cache-Control: no-store` and may use chunked transfer. Discard incomplete responses.

| GET path | Result |
| --- | --- |
| `/api/state` | Monitor status, battery summaries, recent operations and scan results |
| `/api/batteries/<id>` | One battery with detailed readings and analytics |
| `/api/diagnostics` | [On-demand device snapshot](#device-diagnostics) |

Send both headers on every POST, including requests with no parameters. The marker prevents ordinary cross-origin form submissions. It provides no authentication.

```http
Content-Type: application/json
X-Batdog-Request: 1
```

Send a UTF-8 JSON object of at most **512 bytes**. An empty body counts as `{}`. Avoid NUL bytes and the literal sequence `\u0000`. Successful POSTs return **HTTP 202** with one of the acknowledgements below. Operation numbers are examples.

| POST path | Body | Response |
| --- | --- | --- |
| `/api/scan` | `{}` | `{"operation":1}` |
| `/api/register` | [Registration object](#register-a-battery) | `{"operation":2}` |
| `/api/refresh` | `{}` for all or `{"only_stale":true}` | `{"operations":[3,4]}` or `{"operations":[]}` |
| `/api/batteries/<id>/refresh` | `{}` | `{"operation":5}` |
| `/api/batteries/<id>/rename` | `{"name":"Workshop","app_suffix":"123"}` | `{"saved":true}` |
| `/api/batteries/<id>/remove` | `{}` | `{"saved":true}` |
| `/api/settings` | `{"interval_minutes":5}`, integer 1–60 or 0 for Off | `{"saved":true}` |
| `/api/restart` | Exactly `{"confirm":true}` | `{"rebooting":true}` |

### Register a battery

POST `/api/scan` and poll `/api/state` until the matching operation reaches `done`. A failed scan can leave older results visible. Check that `scan_generation` matches the successful scan ID and `scan_pending` is false.

Choose a `discovered` entry with `connectable: true` and `registered: false`. Copy its `address`, `address_type` (0 or 1) and the top-level `scan_generation`. After the first scan in a fresh [simulator](UI_DEV.md#run-the-demo), POST this body to `/api/register` to add **Demo Load**.

```json
{
  "address": "02:00:00:00:00:03",
  "address_type": 0,
  "scan_generation": 1,
  "name": "Workshop",
  "app_suffix": "123"
}
```

Follow the registration operation until completion. Batdog saves the battery only after a valid read and successful storage write. Use `batteries[].id` from state for subsequent requests, here `020000000003-0`. IDs combine the lowercase address without separators and the address type. Names can change or repeat.

Registration and rename require a nonempty `name` of up to 48 UTF-8 bytes. The optional `app_suffix` accepts up to 16 bytes. Omission clears the suffix on rename. Neither field accepts ASCII control characters or DEL. Render names as plain text.

## Follow an operation

A response with `operation` or `operations` acknowledges queued or shared work. Match each number to `operations[].id` in subsequent state polls. The dashboard waits one second between polls with active work and five seconds otherwise.

- `kind` is `scan`, `register` or `refresh`. Repeated requests for the same active work can return an existing ID.
- `state` is `queued` or `running` while active. Terminal states are `done`, `error` and `cancelled`. The operation's `error` string gives the failure reason, otherwise it is empty.
- `attempts` counts started attempts. A first `connect_failed` sets `retry_error` and requeues the same operation for one retry after at least one second. The battery stays pending with its previous completed result. A successful retry keeps `retry_error` but finishes with `state: "done"`. `duration_ms` sums completed attempt durations, excluding queue and retry waits.
- `name` is the label captured when queued. `scheduled` identifies automatic work. An explicit refresh sharing that work clears the flag. Turning checks off cancels queued automatic jobs and lets running and explicit work finish.

Only 24 operation records fit. Their array order can change as slots are reused, and IDs start over after reboot. If an ID disappears or a request loses its response, reread state before retrying. A failed follow-up GET can leave a successful POST in effect.

The dashboard treats an acknowledgement and the following state reload separately. If the reload fails after a scan was accepted, the dashboard keeps the acknowledgement and polls for the result without repeating the scan. Only the most recently started state request can replace the cached state or change the connection indicator.

## Read monitor state

| Fields in `/api/state` | Meaning |
| --- | --- |
| `firmware`, `uptime_ms`, `heap_free` | Version, time since boot and free heap in bytes |
| `available`, `error`, `capacity` | Registry availability, error string (empty on success) and maximum of ten saved batteries |
| `ble_busy`, `ble_faulted`, optional `ble_cleanup_error` | Worker or maintenance reservation, current cleanup fault and last failed cleanup stage since boot. The stage can remain visible after recovery. |
| `monitoring` | `enabled` and `interval_minutes`. An optional `interval_error` indicates fallback to the five-minute default until a successful save. |
| `batteries`, `operations` | Battery summaries and recent job records |
| `scan_generation`, `scan_pending`, `discovered` | Last successful dashboard scan ID (initially 0), active scan flag and up to 32 candidates with `address`, `address_type`, `name`, `rssi`, `manufacturer_id`, `connectable` and `registered` |

### Freshness and retained readings

Two top-level thresholds serve different purposes. `only_stale` can request a read before the displayed sample becomes stale.

| Monitoring | `freshness_ms` and what `only_stale: true` skips | `stale_after_ms` |
| --- | --- | --- |
| On | One interval in milliseconds. Skip a check completed less than one interval ago, even if it failed | Interval plus 60,000 ms |
| Off | Skip a successful sample younger than 30,000 ms if the latest check succeeded | 60,000 ms |

Pending jobs are shared before applying this filter. With checks off, the dashboard can issue one filtered refresh on page load. Only JSON boolean `true` enables filtering.

Both state and detail responses expose these battery fields.

| Fields | Meaning |
| --- | --- |
| `id`, `address`, `address_type`, `name`, `advertised_name`, `app_suffix` | Identity and labels |
| `has_sample`, `age_ms`, `soc_pct`, `voltage_v`, `current_a` | Last good sample. Until one exists, age and measurements are `null`. Zero is a valid reading. |
| `activity`, `stale` | `Charging` above +0.05 A, `Discharging` below −0.05 A, `Idle` between those limits inclusive, `Unknown` without a sample. Stale is true for missing data, a failed last check or an age exceeding `stale_after_ms`. |
| `last_check_result`, `last_attempt_age_ms`, `last_error` | `never`, `ok` or `error`, age of the completed check (initially `null`) and error string. A failed read retains the last good sample. |
| `pending`, `next_check_in_ms` | Outstanding work and time until due. Zero means due, `null` means pending or automatic checks off. |
| Optional `capacity_error` | Saved capacity unavailable. [Repair over USB](ANALYTICS.md#usb-settings) to restore time-to-full estimates. |

Summaries include `estimate_target` (`full`, `empty` or `none`) and `estimate_hours` (`null` when unavailable). Details put both inside `analytics`.

### Battery details

When a sample exists, details add `cells_v`, `temperature_slots_raw_c`, `remaining_ah`, `reported_capacity_ah`, `cycles`, `soh_raw`, `protection_raw` (a 64-bit hex string), `balancing_raw` and `heater_raw`. Read `current_sign_verification` and `provisional_fields` before interpreting them. The [Redodo protocol](PROTOCOL.md) describes the wire format. The browser computes watts as `voltage_v × current_a`.

The `analytics` object groups four more sets of fields.

- `minimum_soc_pct`, `minimum_age_ms` and `minimum_unix_ms`. The timestamp can be `null` before time synchronization.
- `discharge_session`, `discharge_hours`, `discharge_paused`, `discharge_interrupted` and `missed_checks` (capped at three).
- `nominal_capacity_ah`, `capacity_source` and `estimate_observations`.
- `history.slot_ms` is 600,000. `history.end_age_ms` gives the age of the newest slot's start. Decode `history.soc_hex` as 144 ten-minute slots oldest first, two hex digits per percentage and `ff` for a gap. See [analytics and measurement limits](ANALYTICS.md).

## Device diagnostics

`GET /api/diagnostics` reads system counters independently of the registry. The dashboard requests it when **Diagnostics** opens and on **Update snapshot**. It sends no extra periodic requests.

| Fields | Meaning |
| --- | --- |
| `firmware`, `uptime_ms`, `reset_cause` | Running version, milliseconds since boot and the boot banner’s reset label, such as `power_on`, `software`, `brownout` or `unknown`. OTA status uses a separate numeric `reset_reason`. |
| `heap_free`, `heap_min`, `largest_free_block` | Free bytes, sum of per-region minima since boot and largest contiguous block in the byte-addressable heap, sampled before allocating the reply. |
| `ble_synced`, `ble_busy`, `ble_faulted` | Host synchronization, worker or maintenance reservation, and unresolved cleanup. |
| Optional `ble_cleanup_error` | Most recent failed cleanup stage since boot. Check `ble_faulted` to see whether it is still blocking work. |
| `state_failures` | Failed builds of `/api/state` across clients since boot. Excludes failed sends, failed reads and diagnostics requests. |

## Failures and recovery

HTTP errors have the form `{"error":"invalid_interval"}`. These are separate from operation failures reported later in state.

For monitor POSTs, the server checks the headers, request size and JSON object before checking registry availability. An unavailable registry takes precedence over route-specific validation. A rename of an unknown battery returns `not_found` even if the new label is invalid. Restart has its own confirmation and availability checks.

For example, a failed rename can return HTTP 503 with `storage_failed`. Registration verifies the battery before saving it, so the same storage error can appear in a later state poll after HTTP 202. A rejected BLE submission can include a literal `error ` prefix in the operation, as in `error ble_cleanup_fault_reboot_required`.

| HTTP | Error identifiers |
| --- | --- |
| 400 | `incomplete_body`, `invalid_json_string`, `invalid_json`, `invalid_interval`, `invalid_registration`, `invalid_name`, `invalid_confirmation` |
| 403 | `same_origin_request_required` |
| 404 | `not_found` |
| 409 | `queue_full`, `registry_full`, `already_registered`, `scan_expired_scan_again`, `not_a_discovered_battery`, `battery_busy`, `ble_busy`, `boot_unconfirmed`, `restart_pending` |
| 413 | `body_too_large` |
| 415 | `json_required` |
| 503 | `registry_unavailable`, `storage_failed`, `settings_storage_failed`, `out_of_memory` |

Wait for pending work before removal. For expired discovery, use the latest successful scan. A 200 response from `/api/state` can still report degraded operation.

- `available: false` with `registry_storage_unavailable` or `invalid_saved_registry_not_erased` disables scheduling and monitor mutations. A response with an empty battery list in this state does not establish that the registry is empty.
- `monitoring.interval_error` can report `invalid_saved_monitor_settings_not_erased`. A battery's `capacity_error` can report `invalid_saved_capacity_not_erased`. Both allow continued monitoring.
- `ble_cleanup_error` records `scan_cancel_failed`, `connect_cancel_timeout`, `disconnect_start_failed` or `disconnect_timeout`. Use `ble_faulted` for the current state. If set, save [diagnostics](DEVELOPMENT.md#ble-diagnostics-on-hardware) and allow another automatic or manual check. The worker can recover even when a legacy operation error ends in `reboot_required`.

Require user confirmation before requesting a [restart](SETUP.md#restart-the-monitor). An active update or scheduled reboot returns `restart_pending`, an unconfirmed image returns `boot_unconfirmed` and a busy worker returns `ble_busy`. An idle cleanup fault permits restart. HTTP 202 schedules a reboot after about one second. Saved settings and registrations survive, while readings, history and jobs clear.

## Simulator coverage

The [simulator](UI_DEV.md) serves the dashboard routes with synthetic readings and in-memory settings. Its restart is immediate. It does not exercise real BLE retries, cleanup, flash, memory pressure or OTA coordination. See [Firmware architecture](ARCHITECTURE.md) for ownership and persistence. On the device, the [HTTP handlers](../main/web_server.cpp) call the [monitor service](../main/monitor_service.cpp). The [monitor core](../main/monitor_core.cpp) schedules work and the [JSON serializer](../main/monitor_json.cpp) builds state and detail responses.
