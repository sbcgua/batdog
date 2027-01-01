# Development and diagnostics

Use the [setup guide](SETUP.md) for the initial build and USB flash. Run commands from the repository root in Windows PowerShell unless a section specifies Linux.

To follow a reading through the system, start with the [firmware architecture](ARCHITECTURE.md#follow-a-refresh). The [dashboard API](API.md) describes what the browser sees. The [Redodo protocol](PROTOCOL.md) explains how the firmware reads a pack.

## Build and test

- The [SSH builder guide](WSLC.md) covers the pinned ESP-IDF build, loopback SSH access, dated build logs, and container recovery.
- Use the [UI development guide](UI_DEV.md) to preview and test the embedded assets in `main/web/` via the simulator.
- Edit `sdkconfig.defaults` for SDK configuration changes. The build regenerates `build/ttgo-t8/sdkconfig` and also copies selected SDK headers and ATT sources to `build/ttgo-t8/sdk-reference/`.

### Local development checks

For development, start with the [host environment](SETUP.md) and Node.js 24. Install the pinned checks once and repeat after lockfile changes. The demo, USB setup and OTA tools still work without these development packages.

```powershell
./.tools/venv/Scripts/python.exe -m pip install -r tools/dev-requirements.txt
npm.cmd ci --ignore-scripts
```

With Edge installed and the [SSH builder](WSLC.md#start-and-build) running, use one command for the local checks.

```powershell
./.tools/venv/Scripts/python.exe tools/check.py
```

This checks formatting and lint, runs the Python and simulator suites, then requests the SSH build with native tests. Edge runs last so it can replay fresh state and detail responses from the native HTTP suite. The command stops on failure. A successful build replaces local firmware artifacts even if a later browser test fails. Check the final exit code. No board is required and nothing is flashed.

- Add `--host-only` for formatting, lint, Python and simulator checks without Edge or SSH.
- Use `--format` by itself to rewrite C++ sources and headers with clang-format, Python with Ruff and JavaScript with Prettier. Review the diff before running the checks again. Keep formatting separate from behavior changes.
- Prefer one operation per line, named timing constants with units, and comments explaining buffer ownership or synchronization. Keep include order intact for the SDK test fixtures.

### Continuous integration

The [GitHub Actions workflow](../.github/workflows/ci.yml) runs three independent jobs on pushes, pull requests and manual dispatch. Edge and the live SSH connection remain local checks. CI needs no device or SSH credentials.

- **Linux host** checks formatting, lint, Python tools and the Node simulator. It also runs clang-tidy on the portable monitor core and protocol decoder.
- **Linux firmware** runs the same native tests and T8 build as the local SSH builder, using Docker with the [locked image](../tools/idf-image.lock.json).
- **Windows compatibility** checks flash paths, the PowerShell wrapper and the SSH builder, including Git Bash command handling. The tests simulate `wslc` and use only the Python standard library and local command-line tools.

To reproduce the Linux host job with Node.js 24, a C++ standard library and an active Python 3.14 virtual environment, run from the repository root.

```sh
python -m pip install -r tools/host-requirements.lock.txt -r tools/dev-requirements.txt
npm ci --ignore-scripts
python tools/check.py --host-only
clang-tidy main/monitor_core.cpp main/redodo_protocol.cpp -- -std=c++17 -Imain
```

To run just the Windows compatibility tests in PowerShell, use

```powershell
python -m unittest -v tests.test_host_tools.FlashPlanTests tests.test_build_script tests.test_ssh_builder
```

### Individual suites

The [native runner](../tools/native_tests.py) runs before firmware compilation. Inside an activated pinned ESP-IDF image, `python tools/native_tests.py` runs the suites alone under `build/native/`. The SSH service continues to accept only `probe` and `build`.

The [BLE transport tests](../tests/battery_ble_test.cpp) exercise the firmware callbacks with simulated timing, resets and allocation failures. The [OTA tests](../tests/ota_service_test.cpp) simulate boot readiness and rollback decisions. With the host tools installed, run Python checks separately.

```powershell
./.tools/venv/Scripts/python.exe -m unittest discover -s tests -v
./.tools/venv/Scripts/python.exe -m compileall -q tools tests
```

Use Node.js 24 or newer for the simulator suite. The browser suite also uses a locally installed Microsoft Edge and a disposable profile.

```powershell
node tests/dev_server_test.mjs
node tests/web_smoke.mjs
```

The [UI guide](UI_DEV.md#check-a-change) lists outputs and browser scenarios. The standalone Edge command above uses browser fixtures only. To repeat the native response replay after a successful SSH build, run `node tests/web_smoke.mjs build/ttgo-t8/browser-readings.jsonl`. The result file records `native_readings`. BLE, memory, and phone-browser acceptance require separate hardware checks.

## USB serial

List ports with `./.tools/venv/Scripts/python.exe tools/device.py ports`. Replace `COM4` with the port for your board and close competing serial clients before connecting. Set `$port`, then run one command at a time. Both `smoke` and `monitor` reboot the device and clear RAM history.

```powershell
$port = "COM4"
./.tools/venv/Scripts/python.exe tools/device.py smoke --port $port
./.tools/venv/Scripts/python.exe tools/device.py monitor --port $port
./.tools/venv/Scripts/python.exe -m serial.tools.miniterm $port 115200 --raw --eol LF --dtr 0 --rts 0
```

`smoke` checks tokenized pings, malformed-input recovery, software reboot, and serial reopen. It saves a timestamped transcript to `build/ttgo-t8/`. `monitor` requests a software reboot for a fresh boot banner, including firmware/SDK identity, reset reason, and heap. Exit with **Ctrl+C** before opening miniterm. Exit miniterm with **Ctrl+]**.

| Serial command | Use |
| --- | --- |
| `help`, `ping example-1`, `status` | Show commands, check responsiveness, and inspect uptime and free/minimum heap. |
| `reboot` | Request a software restart. |
| `monitor status` | Show the interval and indexed battery check, sample, and due-time information without credentials. |
| `monitor interval 5`, `monitor interval 0` | Save a five-minute check interval or turn automatic checks off. |
| `wifi status`, `network status`, `ota status` | Inspect Wi-Fi, naming/time sync, and OTA state. `wifi status` can show the SSID. |
| `ble status`, `ble scan`, `ble read 1` | Inspect BLE readiness or run an asynchronous scan/read. Use the index from a successful serial scan. |

For an intentional Wi-Fi recovery test on a board that is already connected, use `tools/wifi.py check-recovery --port $port --wait 60` with the host Python interpreter. It asks for the working password, tests rejection of temporary invalid credentials while checking serial responsiveness, then restores the verified credentials. If the process or board loses power midway, rerun [USB Wi-Fi setup](SETUP.md#configure-wi-fi-over-usb).

## BLE diagnostics on hardware

Keep the board near a battery you own and disconnect the Redodo app before scanning and reading. Check that the battery is awake if it doesn’t appear. Use the port from [USB serial](#usb-serial) and replace `1` with the index from your scan. For a clean capture, avoid concurrent web refreshes and consider pausing automatic checks, then restore the interval afterward.

```powershell
./.tools/venv/Scripts/python.exe tools/device.py ble-scan --port $port
./.tools/venv/Scripts/python.exe tools/device.py ble-read --port $port --index 1 --repeat 3
```

Any new scan, including one from the dashboard, invalidates the previous serial indices. After a failed scan, a dashboard scan or a reboot, run `ble-scan` again. Candidate flags are discovery hints. The read connects, sends the known Redodo status query, then disconnects. The helper checks serial responsiveness during BLE work and saves transcripts and structured captures under `build/ttgo-t8/`. Use `--log` and `--capture` to select other output paths. `--repeat` makes independent attempts, and any failed attempt makes the command return nonzero.

When opening a capture session, the helper synchronizes with a ping and requests `ble status`. It discards earlier output from the structured capture. If the worker is busy, wait for it to finish and retry. This prevents an earlier read of the same index from supplying the new result. Keep other serial clients closed.

Each attempt requires `ble accepted`, a matching ping reply and a `ble_result` for the requested operation and index (0 for a scan). Completion can arrive before acceptance. A rejection, conflicting result or missing reply fails the command. Completed attempts remain in the capture file if a later attempt is interrupted.

These USB commands request detailed output for one operation at a time. Dashboard and scheduled reads skip raw serial captures. The worker buffers up to 32 notifications or 518 bytes, whichever fills first. A truncated capture or missing diagnostic JSON can accompany a successful read. Check the capture contents before using it for protocol comparisons.

If a read times out, check distance, wake state, and whether a phone holds the connection. After a scan timeout, check `ble status`. Wait for `synced=1` before retrying. If discovery succeeds but notifications never arrive, check [incoming ATT MTU exchange](PROTOCOL.md#discovery-and-gatt-exchange).

If `faulted=1`, save `ble status` and `monitor status`. Let the next automatic check run or select **Refresh all**. Batdog checks that the host is ready and the previous scan, connection attempt and link have ended before accepting more work. If the warning persists, [restart the monitor](SETUP.md#restart-the-monitor). Operation errors ending in `reboot_required` remain for compatibility. Check `faulted` to tell whether cleanup is still pending.

For comparison, reconnect the app after the ESP32 read and check the same battery. See [decoded fields](PROTOCOL.md#decoded-fields) and [measurement confidence](PROTOCOL.md#measurement-confidence) for the current interpretation and outstanding checks. Keep pack identities in the ignored `.local/batteries.local.txt` inventory and keep raw captures out of Git.

## HTTP diagnostics

Use the [dashboard API](API.md#requests) for routes, headers, example bodies and acknowledgements. [Follow the operation](API.md#follow-an-operation) to distinguish a queued request from a completed check. During a stability run, save evidence before [restarting the monitor](SETUP.md#restart-the-monitor) and start a fresh recording afterward.

From a terminal with access to the device’s LAN, substitute its IP address.

```powershell
./.tools/venv/Scripts/python.exe tools/check_http.py --url "http://<device-ip>"
```

The checker compares embedded assets to the checkout, monitors cached state/details and response times, exercises malformed requests, and verifies scan deduplication. It scans advertisements without reading or changing registered batteries. Results go to `build/ttgo-t8/http-check-*.json`. Use a matching firmware checkout for asset comparison. A local socket permission error calls for rerunning from a terminal with LAN access.

Build logs, screenshots, captures, and the private inventory are ignored by Git. Back them up separately if you need them when moving the checkout. See [verification results](VERIFICATION.md) for hardware observations and local baselines.

## T8 acceptance after an update

Reserve 30–45 minutes for a first pass. Record the current slot, version, digest, registrations, interval and capacity overrides before an approved update. Keep USB recovery available. Stop any existing recorder before using the OTA helper.

1. Check [OTA confirmation](OTA.md#upload-an-update) against the intended build. Verify the opposite slot, expected image digest, confirmed boot and HTTPS availability. Check saved settings after restart. Readings and history start empty. Open **Settings → Diagnostics** and compare the version and uptime with OTA status. Update the snapshot after a scheduled check.
2. Check the dashboard on a phone. Let automatic checks run, open details, refresh one battery and then all batteries. Compare cards, details, chart, signed power and activity. Check the next scheduled cycle.
3. Use **+ Add** and **Scan again**. Verify known packs appear as saved. If a spare pack is available and a new registration is wanted, verify the read completes before the battery is saved. Keep existing registrations intact.
4. With a previously read pack temporarily unavailable, watch for a retry. A final failure should retain the sample, show its age and hide estimates. Restore reachability and check recovery with details open. Record any unobserved steps as untested.
5. Run a [USB scan and repeated reads](#ble-diagnostics-on-hardware). Check busy rejection during other BLE work and retry once idle. If a scan times out, try a fresh scan and read. Opening USB may reset the board. Avoid the rebooting smoke and monitor commands during monitoring.
6. Restore the original interval and close competing clients. Run the [five-minute paired check and then the 72-hour recording](#read-only-hardware-run). Review resets, cleanup stages, retained readings, state failures, heap, largest free block, stack headroom and transport errors. Capture fault evidence before intervening.

Keep deliberate rollback, interrupted writes, power cuts, corrupt settings and forced BLE faults for a separate recovery session with explicit approval and USB access.

## Resource and stability checks

For a quick check without USB or an OTA enrollment, use [Settings → Diagnostics](SETUP.md#check-device-health). Compare snapshots taken after similar workloads. The panel does not record a time series.

The build runs the [HTTP resource test](../tests/http_resources_test.cpp) against the firmware handlers, monitor and pinned cJSON. Look for `HTTP host` and `HTTP virtual` in the build log. The full fixture fills 10 registrations, 24 operations and 32 candidates. Its regression limits are 24 KiB of live response allocations and 1 KiB per allocation. See the [host fixture results](VERIFICATION.md#integration-baseline) for the scope and limitations.

Large JSON responses use HTTP chunked transfer. Read the whole response, including the terminating chunk. The monitor assembles the response under its lock and releases the lock before sending. If it cannot finish building the JSON, it frees the partial buffers and returns HTTP 503 with `{"error":"out_of_memory"}`. A connection lost mid-transfer still requires a fresh request.

### USB heap measurements

Use the [USB recorder](../tools/heap_watch.py) to see how much free memory changes during normal use. Close other serial clients and substitute the board's port. Opening the port can briefly reset some boards. This tool opens it once, synchronizes with a ping and issues only `status` after that. It sends no reboot command and makes no network requests.

```powershell
./.tools/venv/Scripts/python.exe tools/heap_watch.py --port COM4 --duration 900
```

Start with the dashboard and any network recorders closed. Let an automatic check finish, then open one dashboard, view details, refresh all batteries and scan. Note the times of those actions. Let the board settle between steps. For a separate HTTPS comparison, close the dashboard and use the `--https-only` example below in another terminal. Finish with paired polling if needed. Keep the USB session running across the comparisons.

The recorder requests a sample every half second, skipping missed intervals. It saves completed samples to `build/ttgo-t8/heap-*.jsonl`. Each line includes the UTC request time, USB latency, uptime, current free heap, minimum since boot and monitor events received since the previous reply. Events contain operation numbers, attempt or result information and firmware log timestamps. Battery names and raw lines are discarded. A failed attempt can be followed by a retry with the same operation number. A recording can start or end midway through an operation.

Use the sequence of samples to place events in time. The RTOS clock used for `log_ms` and the timer used for `uptime_ms` have different starting points.

Compare current free heap before, during and after each activity. The summary's `sampled_low` can miss brief dips. `heap_min` includes earlier activity and sums [ESP-IDF region minima](https://github.com/espressif/esp-idf/blob/v5.5.6/components/heap/include/esp_heap_caps.h#L206-L215) that may have occurred at different times. A new minimum identifies a time window, not its cause. A decrease in uptime flags an observed restart. Exit code 1 indicates an observed restart or a recorder failure. A timeout stops recording to prevent a late reply from being counted as a fresh sample. **Ctrl+C** preserves completed lines.

### Read-only hardware run

Use a trusted LAN, a computer that will stay awake, and the [enrolled OTA trust file](OTA.md#set-up-ota-once). Replace the IP address and enter the administrator password at the hidden prompt. The [recorder](../tools/soak.py) sends concurrent GETs to HTTP `/api/state` and pinned HTTPS `/ota/status`. It leaves registration, scans, refreshes, settings and firmware alone. Stop the recorder before using another OTA client.

Start with five minutes at a two-second interval. Keep the dashboard open and check a few details during scheduled reads. For a longer run, use the second command for 72 hours. Both time arguments are in seconds. Use `--trust <path>` for a different enrollment.

```powershell
./.tools/venv/Scripts/python.exe tools/soak.py --url "https://<device-ip>" --duration 300 --interval 2
./.tools/venv/Scripts/python.exe tools/soak.py --url "https://<device-ip>" --duration 259200 --interval 30
```

To measure the load from authenticated status alone, leave the dashboard closed and run the following command. Each poll establishes a new TLS connection. The firmware also checks the running image digest before reporting status. In this mode the JSONL `http` field is null and the battery and BLE counters have no observations.

```powershell
./.tools/venv/Scripts/python.exe tools/soak.py --url "https://<device-ip>" --duration 120 --interval 2 --https-only
```

Keep automatic checks enabled. For mixed coverage, first obtain good readings, then let one pack go out of range while others remain reachable. Check that the dashboard keeps the old reading and its age, shows the final error and hides the estimate. Bring the pack back and verify recovery on its card and open details. Record actual battery, operation and candidate counts. A smaller fleet leaves full hardware capacity untested.

Each poll appends to `build/ttgo-t8/soak-*.jsonl`. The file contains timings, counts, firmware identity and diagnostics. Battery identifiers and readings stay in memory. Compare early and late samples under similar load. HTTP and HTTPS sample heap at different points, with TLS active during HTTPS status.

For a separate recording host, copy `tools/soak.py`, `tools/ota.py`, `tools/device.py`, `tools/wifi.py` and `.tools/ota/device.json`, preserving their relative paths. The recorder uses only the Python standard library with SSL support. Run `python3 tools/soak.py` with the same options. The enrolled file contains the public certificate and password derivation parameters. Enter the password at the prompt.

| Field | Interpretation |
| --- | --- |
| `latency_ms`, HTTP `bytes` | Client elapsed time per request and decoded response size. |
| `heap_free`, `heap_min`, `largest_free_block` | Current free bytes, minimum since boot and largest available block during status. |
| `state_heap_min`, `state_block_min` | Lowest free 8-bit heap and lowest largest block sampled with a complete state response buffered before sending. |
| `state_build_max_us`, `state_failures` | Longest successful state build in microseconds including lock wait, and failed builds since boot across all HTTP clients. |
| `http_stack_min`, `https_stack_min`, `ble_stack_min`, `main_stack_min` | Minimum unused stack bytes reported by the HTTP, HTTPS, BLE worker and main tasks. Unsampled values are null in status and omitted from the recording. |
| `ble_busy_polls`, `mixed_polls`, `verified_retained` | Polls during BLE work, polls with both good and failed checks, and failed pack observations matching the preceding sample time within 100 ms and all three summary readings. |
| `http.ble_faulted` | Whether BLE work is blocked pending cleanup. A poll with this flag counts as a failed poll even if both requests succeeded. |
| `http.ble_cleanup_error` | Last failed cleanup stage since boot, if any. Possible stages are `scan_cancel_failed`, `connect_cancel_timeout`, `disconnect_start_failed` and `disconnect_timeout`. The value survives recovery. |
| `http.operation_errors` | Newly observed completed failures and retried operations, including successful retries. The first poll can include older jobs. The device retains only 24 jobs, so polling can miss events. Unknown error text becomes `other_error`. |

Inspect the coverage counts even if the command succeeds. Older firmware may omit metrics. Concurrent requests alone cannot establish exact overlap on the board. `observed_resets` counts decreases in HTTPS uptime and can miss a restart between samples. A later sample may reflect an intervening successful read.

Exit code 1 indicates a failed poll, an observed restart, new state build failures, or dropped or changed retained samples. A normal final battery error is expected during an outage. HTTPS rejection stops the run. **Ctrl+C** ends it early and preserves completed lines.
