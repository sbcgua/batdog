# Development and diagnostics

Use the [setup guide](SETUP.md) for the initial build and USB flash. Run the commands below from the repository root in Windows PowerShell.

## Build and test

- The [SSH builder guide](WSLC.md) covers the pinned ESP-IDF build, loopback SSH access, dated build logs, and container recovery.
- Use the [UI development guide](UI_DEV.md) to preview and test the embedded assets in `main/web/` via the simulator.
- Edit `sdkconfig.defaults` for SDK configuration changes. The build regenerates `build/ttgo-t8/sdkconfig` and also copies selected SDK headers and ATT sources to `build/ttgo-t8/sdk-reference/`.

The build runs the native C++ suites before compiling firmware. The [BLE transport tests](../tests/battery_ble_test.cpp) exercise the firmware callbacks with simulated timing, resets and allocation failures. The [OTA tests](../tests/ota_service_test.cpp) simulate boot readiness and rollback decisions. With the host tools installed, run Python checks separately.

```powershell
./.tools/venv/Scripts/python.exe -m unittest discover -s tests -v
./.tools/venv/Scripts/python.exe -m compileall -q tools tests
```

Use Node.js 24 or newer for the simulator suite. The browser suite also uses a locally installed Microsoft Edge and a disposable profile.

```powershell
node tests/dev_server_test.mjs
node tests/web_smoke.mjs
```

The simulator suite writes to `build/dev-server/`. Browser fixtures and screenshots go under `build/web-tests/`. Fixture results cover UI behavior at different registry sizes. BLE, memory, and phone-browser acceptance require separate hardware checks.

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

From 0.6.3, the USB commands above opt into detailed output for that operation. Dashboard and scheduled reads skip raw serial captures. The worker buffers up to 32 notifications or 518 bytes, whichever fills first. A truncated capture or missing diagnostic JSON can accompany a successful read. Check the capture contents before using it for protocol comparisons.

If a read times out, check distance, wake state, and whether a phone holds the connection. After a scan timeout, check `ble status`. Retry once `synced=1` and `faulted=0`. If cleanup could not be confirmed (`faulted=1`), capture the status and reboot before further BLE work. Keep the pinned SDK’s GATT-server/peripheral support enabled, since incoming battery-initiated MTU negotiation depends on it.

For comparison, reconnect the app after the ESP32 read and check the same battery. Negative current was verified in a known-discharge test. Positive charging, current magnitude, capacity/health values, temperature slots, and status flags still need protocol validation. Keep pack identities in the ignored `docs/batteries.local.txt` inventory and keep raw captures out of Git.

## HTTP diagnostics

From a terminal with access to the device’s LAN, substitute its IP address.

```powershell
./.tools/venv/Scripts/python.exe tools/check_http.py --url "http://<device-ip>"
```

The checker compares embedded assets to the checkout, monitors cached state/details and response times, exercises malformed requests, and verifies scan deduplication. It scans advertisements without reading or changing registered batteries. Results go to `build/ttgo-t8/http-check-*.json`. Use a matching firmware checkout for asset comparison. A local socket permission error calls for rerunning from a terminal with LAN access.

The read endpoints are `GET /api/state` and `GET /api/batteries/<id>`. UI actions use JSON POSTs with `X-Batdog-Request: 1`. Scan, registration, refresh all, and interval updates use `/api/scan`, `/api/register`, `/api/refresh`, and `/api/settings`. Per-battery actions use `/api/batteries/<id>/{refresh,rename,remove}`. Poll state for any returned operation ID. The [UI development guide](UI_DEV.md) describes the simulator subset. See the [firmware handlers](../main/web_server.cpp) and [monitor service](../main/monitor_service.cpp) for device request and response fields.

Build logs, screenshots, captures, and the private inventory are ignored by Git. Back them up separately if you need them when moving the checkout. See [historical verification notes](NOTES.md) for dated evidence.
