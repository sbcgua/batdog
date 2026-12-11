# Batdog

ESP32 firmware for monitoring Redodo 12.8 V, 100 Ah RG24 Bluetooth batteries. The agreed design targets ten registered batteries, a responsive iPhone/laptop web interface, and one-time USB Wi-Fi setup. See [the plan](docs/PLAN.md) and [architecture/verification notes](docs/NOTES.md).

**Resuming development:** start with [docs/RESUME.md](docs/RESUME.md). UI refinement, authenticated OTA and periodic monitoring are accepted on the T8. Firmware 0.6.1 includes the approved analytics, UI refinements and B1 favicon. The user reports the OTA update works and continues testing. MQTT/Home Assistant remains explicitly postponed; hardware selection remains later. The local battery reference and build evidence are intentionally ignored by Git; retain this workspace or back them up separately when moving machines.

**Acceptance update, 2026-12-10:** The user reports that the 0.5.0 monitor worked for approximately 24 hours with no issues noticed. Periodic monitoring is accepted for normal use. This is user-reported operational evidence without a new uptime/heap trace; OTA interruption/rollback, longer measured mixed-result stability and protocol-field verification remain tracked separately.

**Prepared 0.6.2:** Battery details add signed power in watts (voltage × current, one decimal; positive charging, negative discharging). Fresh charging current is green and discharging current red in light/dark themes; idle/stale/offline current is neutral. Power is computed in the browser from the same reading, with no new device history/storage/API fields. Build and browser checks pass; authenticated OTA upload is pending. The device remains on 0.6.1 until that update.

**Current UI update: 0.6.1 (2026-12-11, OTA confirmed).** Offline header uses only the status circle, with its tooltip retained. Cards show current followed by time to full/empty; voltage remains in details. The discharge-session label has hover/focus/tap help explaining idle time. Build/native/host/simulator/browser checks pass. The user selected B1 (winged puppy) as the favicon and retained A2 (angled battery) as an alternative; see [retained designs](design/favicon-options/index.html). A 6771-byte 16/32/48px icon is embedded in the image. The user confirms the OTA update works and reports mDNS/NTP now work after router configuration changes. A read-only HTTP check independently confirms the new version/assets/favicon and retained four-entry registry/ten-minute interval. Date formatting currently follows the browser default locale/timezone; no locale is forced. COM remains disconnected.

**Previous analytics baseline: 0.6.0.** Battery details gain a 24-hour SOC chart (ten-minute resolution), lifetime minimum with date/relative age, discharge-session duration including idle, and up-to-three-reading estimates to empty/full. Analytics live only in RAM and start empty after restart/update. Default `batdog.local`, router NTP and per-battery nominal capacity can be configured through `tools/settings.py`. The T8 is flashed, eight native suites/65 Python tests/simulator/browser checks pass, and four real refreshes, settings persistence, NTP date conversion and TLS/BLE/HTTP coexistence passed. The user's saved ten-minute interval and credentials were retained; the 50 Ah pack has its nominal override. See [analytics/settings documentation](docs/ANALYTICS.md) for commands and limitations. The router did not synchronize during the test; a temporary public NTP override worked and was restored to router. Same-LAN `.local` resolution and user UI review remain to be checked.

**Accepted monitoring baseline: 0.5.0.** Periodic monitoring uses a saved five-minute default, a 1-60-minute range and Off. Use **Automatic checks** below the battery cards to change it. Hardware checks passed for Off/interval restart persistence, four real battery reads, and repeated timer-driven reads; Wi-Fi, the registry and the enrolled OTA certificate were retained. The monitor reads through the existing BLE queue without a browser; cards show the next check, and details show the last check/outcome and last good sample. Authenticated HTTPS OTA and a rollback-enabled bootloader are installed on the T8. The compact UI is user-accepted on hardware. The first real HTTPS upload and boot confirmation passed in the user terminal. For setup and subsequent updates, use the commands in [docs/OTA.md](docs/OTA.md). At that baseline, 62 Python tests and six native suites passed. Physical interrupted-update/rollback and a fresh authenticated-upload memory check remain tracked separately from the newer TLS/BLE coexistence observations.

**Previous monitor acceptance (0.3.2):** The T8 serves an embedded HTTP monitor with cached overview/details, scan/add, editable names, refresh, and removal, using a persistent ten-battery registry and one BLE worker. The user confirmed those main flows on two real batteries, including rename/remove/re-add and standalone iPhone Safari operation with saved registrations. Restart/power-loss persistence and automatic retry recovery are verified. The HTTP checker passes, with scan deduplication and polling up to 311 ms in this run. Build, serial smoke, three native C++ suites, all 53 Python host tests, and empty/five/ten-battery browser fixtures pass. Synthetic fleet tests remain separate from two-pack hardware acceptance and broader radio/protocol reliability checks. The agent's Windows environment blocks direct LAN sockets, so user-run checks supply actual HTTP evidence.

Wi-Fi setup, credential persistence through software reboot and physical power loss, and recovery from rejected credentials were verified on 0.3.0 before this increment. Wi-Fi/BLE coexistence yielded five successful telemetry reads from six attempts; one BLE connection failure recovered, and all sampled Wi-Fi/serial checks passed. Optional MQTT and later boards remain future phases; periodic monitoring is user-accepted after the reported 24-hour run.

**UI development:** the dependency-free [Node.js simulator](tools/dev_server.mjs) serves the firmware web assets and four synthetic batteries through scan/add. Each server restart starts with an empty registry. Browser reload keeps process state and loads the compact overview. Tap a battery card to see details and use Refresh, Rename, or Remove. See [docs/UI_DEV.md](docs/UI_DEV.md) for preview and verification. Hardware work is postponed. M5Stamp C3 is now owned, a LILYGO T-Display is under consideration, and Stamp Pico is optional.

**Historical phase-1 checkpoint:** firmware 0.1.0 built with ESP-IDF v5.5.6, flashed through COM4, and passed ping/pong, malformed-input recovery, software reboot, serial-port reopen, and a repeat after physically unplugging/reconnecting USB. Wi-Fi, BLE and the web monitor have since reached the 0.3.2 checkpoint above.

**Historical phase-2 checkpoint:** firmware 0.2.1 passed serial smoke checks and read real telemetry from three batteries; a fourth was subsequently verified. Battery-initiated MTU negotiation succeeded at 131 bytes. An initial run had ten of thirteen reads succeed in about 1.5–2.2 seconds; three connection failures recovered cleanly, and all concurrent serial pings passed. The user confirmed SOC (100%, 100%, 68%) and voltage agreed with the Redodo app at its displayed precision. A subsequent known-discharge test confirmed negative current means discharge. Positive charging, current magnitude, temperatures, and other provisional fields remain under validation. The phase-1 measurements below describe firmware 0.1.0.

Verified hardware: ESP32-D0WD revision 1.0, two cores, 40 MHz crystal, 4 MB flash, and a CP210x USB-to-UART bridge. The application binary is 185,456 bytes; initial free heap was 301,508 bytes. These observations replace assumptions based solely on the generic T8 product page; external PSRAM has not been tested or required.

## Periodic battery checks

Open **Automatic checks**, choose Off or an interval from 1 to 60 minutes, then Save. The default is five minutes. The setting survives restart and normal USB/OTA updates; telemetry stays in RAM. After a restart with monitoring enabled, the first queued checks begin after five seconds. Each battery is next due one interval after its completed attempt, including failures. A manual read satisfies that battery's due time; manual/timer requests share an existing pending job. One due batch finishes before another begins, with no catch-up bursts after scans, slow reads or OTA.

Off cancels queued scheduled reads; an active read and explicit manual requests finish. Refresh all and per-battery Refresh remain available. Scheduled mode opens the page from cached data without starting extra reads. Off preserves the original one-time page-load freshness request (30 seconds); ordinary status polling never reads batteries.

Cards show the last good reading's age and next-check countdown. Details also show the last completed check/outcome. Failed reads immediately show an error and retain the old sample. Otherwise a sample becomes stale after the selected interval plus a one-minute grace; Off uses the previous 60-second stale threshold. Ages and countdowns use uptime and need no internet/time server. Temporarily disable phone Bluetooth or disconnect Redodo when comparing real pack readings so it does not hold the battery connection.

USB diagnostics, useful when LAN access is unavailable:

```text
monitor status
monitor interval 0
monitor interval 5
```

`monitor status` is a bounded credential-free summary with indexed battery check/sample ages and due times. The interval commands use the same saved setting as the page; zero means Off. The HTTP contract adds `POST /api/settings` with `{"interval_minutes": 5}` and the existing same-origin JSON request header. `GET /api/state` adds `monitoring`, `stale_after_ms`, and per-battery `last_check_result`/`next_check_in_ms`; a pending read or Off has no next-check countdown. See RESUME.md for current hardware evidence.

## Preview and develop the UI without an ESP32

With Node.js 24 or newer available, run from the repository root:

```powershell
node tools/dev_server.mjs
```

Open [http://127.0.0.1:8080](http://127.0.0.1:8080). No npm install, container, Wi-Fi credentials or USB connection is needed. To check it manually:

1. The saved list starts empty. Choose **Add battery**, wait for the scan, then add the four demo batteries.
2. Confirm **Demo Full: 100%, Idle; Demo Half: 50%, Idle; Demo Load: 80%, Discharging; Demo Charge: 30%, Charging**. Try Refresh all, individual Refresh, details, Rename and Remove/re-add.
3. Reload the browser: the saved list remains. Edit files in `main/web/` and reload to see changes; these are the same assets embedded in firmware.
4. Stop with **Ctrl+C**, then rerun the command: registrations, names, samples and operations are cleared. State is shared across browser tabs only while this process runs; no persistence is written.

For another port use `node tools/dev_server.mjs --port 8081`. For iPhone preview on the same LAN, explicitly bind `node tools/dev_server.mjs --host 0.0.0.0 --port 8080`, then open `http://<PC-LAN-IP>:8080` on the phone. Windows Firewall may need to allow that local connection; binding is loopback-only by default. LAN mode exposes only the fake device, not the real ESP32.

Optional retained-error scenario: `node tools/dev_server.mjs --fail-refresh` makes Demo Load register successfully but fail subsequent refreshes while retaining its last good sample. SOC/current are otherwise fixed; successful refreshes renew sample ages. The simulator reproduces the UI API and short serialized jobs, not BLE timing, protocol behavior or hardware memory use.

Run the dependency-free simulator checks with:

```powershell
node tests/dev_server_test.mjs
```

The checks save `build/dev-server/result.json`. Browser layout/interaction checks remain `node tests/web_smoke.mjs`; live desktop/iPhone preview is separate from the automated server checks. See [the UI handoff](docs/UI_DEV.md) for the contract and scope of later design work.

## Build environment

Builds use the official `espressif/idf:v5.5.6` Linux container through WSL's `wslc`. Docker Desktop and a native ESP-IDF installation are not needed. Flashing and serial debugging run directly on Windows in a project-local Python environment.

Prerequisites:

- Windows with WSL/wslc working in your normal terminal. WSL/wslc 3.0.3.0 is installed here; `wslc run --rm hello-world` was confirmed by the user.
- Python 3.10 or newer with pip/venv for the host tools. Python 3.14 and the recorded dependency lock were verified on this machine. To use another interpreter for a fresh host setup, pass its path to the setup script.
- TTGO T8 connected using a USB data cable; its current port is COM4.
- Internet access for the initial container pull and host dependency installation. Later builds reuse the cached image.

Run all commands below from the repository root in a normal Windows PowerShell terminal. Commands launch a new PowerShell process with `RemoteSigned` for the local scripts, without changing the machine's execution policy or loading your profile. The quoted forward-slash script paths also work when launching these PowerShell scripts from Git Bash; unquoted Windows backslashes can be consumed by Bash.

### Build firmware

Use the persistent SSH builder for both manual and agent builds. Start it once from your normal terminal, then build through the local Python helper:

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File "./tools/build-container.ps1"
./.tools/venv/Scripts/python.exe tools/ssh_builder.py probe
./.tools/venv/Scripts/python.exe tools/ssh_builder.py build
```

This uses the pinned ESP-IDF image as an ordinary Linux `builder` user. The container exposes only the project's `probe` and `build` commands over loopback SSH; the agent does not need direct access to wslc. See [WSLC operation and recovery](docs/WSLC.md) for first-time agent-key authorization and container lifecycle commands. Install the isolated Windows host tools below first on a fresh checkout.

Build output streams to the console and `build/ttgo-t8/build-ssh.log`. Every attempt also saves a separate `build-ssh-<UTC timestamp>.log` and matching JSON with start/end times and the remote exit code. Successful and failed attempts remain available for analysis; logs and artifacts are Git-ignored and need a separate backup if moving workspaces. An interrupted client may leave the exit code unknown (`null`).

The original one-shot build command remains available for a workflow that does not use the SSH builder:

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File "./tools/build.ps1"
```

That legacy script runs as root inside its container and replaces `build/ttgo-t8/build.log`. Do not alternate it with SSH builds in the same output tree: root-owned files can prevent the ordinary builder from updating them. Use only one build at a time; SSH locking does not cover the one-shot script. The earlier root-owned output and captures were preserved under `build/history/legacy-root-20261022T200400322Z` when this workspace switched to SSH builds.

On first use, the script pulls the versioned image and saves its immutable registry digest to `tools/idf-image.lock.json`. Subsequent builds use that digest. Commit the generated lock after the first successful build. The script checks the SDK version inside the image and verifies that Windows can see `build/ttgo-t8/flasher_args.json` afterward.

Outputs are under `build/ttgo-t8/`, including `batdog.bin`, bootloader, partition table, generated SDK configuration, flash metadata, and `build-environment.json`. The build does **not** flash or open the serial port. The first pull can take time and disk space.

The build wrapper mounts this repository at `/project` and invokes `python /project/tools/container_build.py` through the image's normal ESP-IDF entrypoint. The Python helper runs `idf.py -B /project/build/ttgo-t8` with the target-specific generated configuration and the checked-in defaults. Container runtime details are kept out of firmware code.

Both workflows compile/run the independent C++ protocol tests using the container's host compiler. Generated `build/ttgo-t8/sdkconfig` is regenerated from `sdkconfig.defaults` on each build: make configuration changes in the checked-in defaults, not in that generated file. This ensures phase-1 Bluetooth-disabled settings do not silently override the phase-2 BLE configuration. Optional Wi-Fi instruction-RAM speed optimizations are disabled to leave room for simultaneous Wi-Fi and BLE; throughput is secondary to the monitor's small updates.

Selected SDK headers and ATT implementation files are copied to `build/ttgo-t8/sdk-reference/` for debugging against the exact pinned container version. They are generated, ignored by Git, and do not need to be edited.

To repeat the container invocation manually after the image lock exists:

```powershell
$image = (Get-Content .\tools\idf-image.lock.json -Raw | ConvertFrom-Json).image
$projectPath = (Get-Location).Path
wslc run --rm --mount "type=bind,source=$projectPath,target=/project" --workdir /project --env IDF_TARGET=esp32 $image python /project/tools/container_build.py
```

### Install the isolated Windows host tools

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File "./tools/setup-host.ps1"
```

To choose another installed Python interpreter:

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File "./tools/setup-host.ps1" -Python 'C:\Path\To\Python\python.exe'
```

This creates `.tools/venv` and installs esptool 5.1.0 and pyserial 3.5 there. The first successful installation records all resolved dependency versions in `tools/host-requirements.lock.txt`; commit it after validation. Later setup runs install from that lock. No global Python packages or environment activation are needed. The image lock and dependency lock are intentionally tracked once generated; build output and the virtual environment are ignored by Git.

### Configure Wi-Fi through USB

After flashing, run this helper in an interactive terminal:

```powershell
./.tools/venv/Scripts/python.exe ./tools/wifi.py setup --port COM4
```

Enter the SSID and password at the prompts. Password input is hidden, and the helper refuses an echoing-input fallback. It accepts a 1–32-byte UTF-8 SSID and a WPA2/WPA3 Personal passphrase of 8–63 UTF-8 bytes, or a 64-digit hexadecimal WPA2 PSK. This ESP32 uses 2.4 GHz Wi-Fi; open/WEP/enterprise provisioning is not implemented. Do not put the password in command-line arguments or this repository.

The helper saves no serial transcript and suppresses raw device traffic, including unexpected echoes. SSID/password are base64-encoded for bounded ASCII USB commands; this encoding is not encryption. Credentials travel through the local USB serial connection, not a setup hotspot or HTTP endpoint. Firmware validates both fields before storing one versioned credentials blob in NVS, clears its staging/input buffers, and does not print the password. Standard NVS storage here is not encrypted against physical flash extraction.

Saved credentials survive reboot and ordinary flashing with the current partition layout. At boot, the firmware restores them without rewriting the credentials record. Connection and DHCP handling run asynchronously, with a 20-second attempt deadline and retry delays increasing from one to sixty seconds. Failed authentication preserves USB setup access; rerun setup to replace credentials. After the helper's connection wait expires it returns nonzero, but saved credentials remain and device retries continue.

```powershell
./.tools/venv/Scripts/python.exe ./tools/wifi.py status --port COM4
./.tools/venv/Scripts/python.exe ./tools/wifi.py forget --port COM4
```

Status shows availability/configuration, connection state, IP, disconnect reason, and retry delay. The firmware's raw `wifi status` also includes SSID, never the password. `forget` explicitly removes the saved network and stops Wi-Fi; it does not erase the battery registry or other NVS namespaces. Close any other serial monitor before using the helper. Firmware 0.3.1 serves the HTTP monitor once Wi-Fi connects.

To check recovery from rejected credentials on an already connected device:

```powershell
./.tools/venv/Scripts/python.exe ./tools/wifi.py check-recovery --port COM4 --wait 60
```

Enter the current working password at the hidden prompt. The helper uses the already connected SSID, verifies the supplied password, saves a generated wrong password, and checks for an authentication/handshake failure while testing serial replies. It then restores the verified working credentials, including after a timeout, command failure, or Ctrl+C, and waits for reconnection. It prints only public diagnostics/status and saves no raw serial transcript. A missing access point alone cannot pass the authentication check. Keep the device powered and the helper running; after an abrupt process/power loss, rerun `setup` if needed. A typo in the initial password stops verification and also requires correcting it with `setup`.

### Use the web monitor

Open `http://<device-ip>/` on the trusted LAN, using the IP reported by the Wi-Fi helper or serial log. No monitor password or internet connection is required. The page, script, and styles are stored in the firmware; there is no frontend build step or CDN.

- Choose **Add battery** to scan. Close Redodo and disconnect its phone Bluetooth connection before querying a battery. Select a device you own, enter a friendly name and optional app serial suffix, then save. Batdog validates a telemetry read before persisting registration; a failed validation appears in Recent activity.
- The overview shows cached SOC, voltage/current, Charging/Discharging/Idle, sample age, and read errors. Opening the page refreshes missing/failed readings or samples older than 30 seconds. **Refresh all** and per-battery **Refresh** read asynchronously; repeated requests share an active job.
- Select a battery name for details. Rename/remove affect this monitor's registry, not BMS settings. Names and identities survive reboot and ordinary updates. Telemetry stays in RAM and is Unknown after reboot until read.
- Read failures retain the last valid sample with an error and stale indication. Samples older than 60 seconds also show stale; a failed read never becomes a fresh zero/Idle sample. Idle uses a 0.05 A current deadband. Capacity/health/temperature-slot/raw-flag interpretations remain provisional, as explained in the detail view.

Only one BLE operation runs at a time. A transient connection failure gets one delayed retry, after which its error stays visible and other batteries proceed. Phones and other readers can occupy a battery's BLE connection; keep Redodo disconnected while using Refresh.

Manual HTTP validation (requires LAN access from your normal terminal):

```powershell
./.tools/venv/Scripts/python.exe tools/check_http.py --url "http://<device-ip>"
```

The checker verifies embedded assets against this checkout, cached state/details, malformed-request handling, scan deduplication, and response times while scanning. It scans advertisements but does not register, rename, remove, or query batteries. Dated results are saved under `build/ttgo-t8/http-check-*.json`, including the failed request's case, method, expected/received status, body length, and transport error. A socket permission error from the agent shell is not a device HTTP result; run the command from your normal terminal.

Optional browser fixture checks use installed Node 24+ and Microsoft Edge, without npm packages:

```powershell
node tests/web_smoke.mjs
```

This uses a loopback fixture server and separate ignored browser profile for empty/five/ten-battery views, activity/stale/error display, details/add/rename/remove, and mobile overflow. The suite passed in the user's normal Windows terminal; results/screenshots go to `build/web-tests/`, and the passing checkpoint is archived in `passed-20261114T103718603715Z/` there. Run it from the normal terminal because the agent's restricted context cannot start the renderer. Actual iPhone Safari and standalone-power checks passed separately on two real batteries; fixture results do not claim a physical ten-battery test.

The JSON API exposes `GET /api/state` and `GET /api/batteries/<id>`. Actions use `POST /api/scan`, `/api/register`, `/api/refresh`, or `/api/batteries/<id>/{refresh,rename,remove}` with JSON and `X-Batdog-Request: 1`. Mutations return promptly with an operation identifier (or saved acknowledgement); poll `/api/state` for queued/running/done/error. Registration requires the last completed `scan_generation`, address/type, name, and optional `app_suffix`. No Wi-Fi password/configuration or BMS control endpoint is exposed.

### Identify and flash the T8

Close other serial monitors first: only one process can own COM4.

```powershell
./.tools/venv/Scripts/python.exe ./tools/device.py ports
./.tools/venv/Scripts/python.exe ./tools/device.py info --port COM4
./.tools/venv/Scripts/python.exe ./tools/device.py flash --port COM4
```

The information command probes the actual chip and flash. Confirm the target is the original ESP32 with at least 4 MB flash before flashing this layout. Flashing replaces the board's existing application, bootloader, and partition table. This phase does not perform a full flash erase. Initial project flashing also writes the OTA selection metadata; later firmware-only updates will need their own procedure to preserve slot state.

The flash helper reads offsets, filenames, and flash settings from the generated `flasher_args.json`, translates file paths to Windows, and rejects wrong-target, missing, overlapping, out-of-range, or outside-build images. It does not depend on container-only Linux paths or manually copied offsets. Upload speed defaults to 460800; for unreliable cables/bridges retry with:

```powershell
./.tools/venv/Scripts/python.exe ./tools/device.py flash --port COM4 --flash-baud 115200
```

The conservative defaults are ESP32, DIO, 40 MHz flash, 4 MB, UART0 at 115200 8N1, and no required PSRAM. The partition table already reserves two 1.875 MiB application slots for later OTA; no OTA endpoint exists yet. Do not use this firmware as a validated Stamp Pico or C3 build: hardware rollout remains a later phase.

## Verify serial debugging

After flashing:

```powershell
./.tools/venv/Scripts/python.exe ./tools/device.py smoke --port COM4
```

The automated check synchronizes with a unique ping token, checks status, verifies ten tokenized pings, exercises invalid/oversized-input recovery, requests a software reboot, captures its new boot banner, verifies ten more pings, then closes/reopens COM4 and checks another reply. It returns nonzero on failure. Boot noise, a partial USB read, or an old pong cannot count as a matching response.

Timestamped transcripts are saved to `build/ttgo-t8/serial-smoke-*.log`; an explicit path can be supplied with `--log`. Logs and diagnostics in this phase contain no Wi-Fi credentials.

For a live view of diagnostics (this command deliberately requests a software reboot to capture the banner):

```powershell
./.tools/venv/Scripts/python.exe ./tools/device.py monitor --port COM4
```

Press Ctrl+C to close it. For an interactive terminal instead:

```powershell
./.tools/venv/Scripts/python.exe -m serial.tools.miniterm COM4 115200 --raw --eol LF --dtr 0 --rts 0
```

Press Ctrl+] to exit miniterm. Available commands, terminated by Enter, are:

| Command | Response |
| --- | --- |
| `ping` | `pong` |
| `ping example-1` | `pong example-1` |
| `status` | Board, uptime, free heap and minimum free heap |
| `reboot` | `rebooting`, followed by boot diagnostics and `ready ...` |
| `help` | Command list |
| `ble status` | BLE initialization, synchronization, busy, and cleanup-fault state (0.2.0+) |
| `ble scan` | Asynchronous eight-second scan and indexed device results (0.2.0+) |
| `ble read 1` | Asynchronous read of scan result 1, then disconnect (0.2.0+) |

Ping tokens accept 1–48 letters, digits, hyphens, or underscores. Lines are bounded to 127 printable characters; rejected input is discarded through the next newline so the next command can recover. Arbitrary input is not echoed back.

The boot log reports firmware/SDK/build identity, chip model/revision/core count, detected flash size, reset reason, and available heap. After the automated check, a manual power-cycle/reconnect check is still useful: reconnect the T8, confirm its COM port, and rerun `smoke`.

## Phase 2: discover and test batteries

This phase uses serial commands; Wi-Fi and the web page are still future work. Build using the same `build.ps1` command, flash, and run `smoke` first to verify the serial interface still works after enabling BLE.

Before connecting to a battery:

1. Put the T8 within about 1–2 metres of the nearby Redodo batteries for the initial test.
2. If useful, note SOC/voltage/temperature in the Redodo iPhone app first. Then disconnect and close the app; temporarily switch Bluetooth off in iPhone Settings to prevent it reconnecting during the ESP32 test.
3. No Windows Bluetooth pairing is needed for this initial GATT test. If the battery is not advertising, confirm it is awake with the official app and disconnect again; follow manufacturer wake instructions if necessary.

Scan from PowerShell or Git Bash:

```powershell
./.tools/venv/Scripts/python.exe ./tools/device.py ble-scan --port COM4
```

Each `ble_device` line includes index, advertised name, Bluetooth address/type, RSSI, advertised service UUIDs, manufacturer ID, and a candidate flag. An unnamed device remains visible. Candidate is a discovery hint, not a compatibility claim. The firmware retains up to 32 nearby devices and prioritizes likely batteries if non-battery advertisers fill the table. Scanning does not connect or send battery commands.

The development battery inventory is kept locally in `docs/batteries.local.txt`, intentionally ignored by Git. It maps physical/advertised identifiers to friendly app names and app-visible serial suffixes. Use the app name plus that suffix for phone-app comparisons. Scan indices in the reference are temporary; rescan and use the current indices after a reboot or flash.

Read a selected battery using its index from the latest scan:

```powershell
./.tools/venv/Scripts/python.exe ./tools/device.py ble-read --port COM4 --index 1 --repeat 3
```

Replace `1` with the selected result. Indices live only in RAM and change after a scan or reboot; rescan afterward. Do not run `smoke` between scanning and reading because its reboot clears the scan table. Reads discover GATT services/characteristics/descriptors, subscribe to FFE1 notifications, send only the known 0x13 status request to FFE2, capture responses, and disconnect. Firmware has no arbitrary BMS command interface and sends no battery control/settings commands.

The helper checks a concurrent ping during each BLE operation, saves a serial transcript, and saves structured captures under `build/ttgo-t8/ble-scan-*.json` or `ble-read-*.json`. Override paths with `--capture` and `--log`. Captures include notification boundaries, complete accepted frames, per-attempt result and duration, and provisional decoded samples. Repeated reads exercise cleanup and reconnect behavior without another scan.

Sample fields initially include pack/cell voltage, signed current, SOC, remaining/reported capacity, cycles, raw SOH, five raw temperature slots, and raw status/flag words. Decoder output is explicitly provisional until checked against the official app: current sign, temperature-slot meanings/count, capacity semantics, and flag meanings require verification. Zero temperature slots may be unused; do not treat all five as confirmed physical sensors. Unsupported profiles or implausible values produce an error instead of a fabricated reading. Raw captures remain available for investigation.

Charging/Discharging/Idle will be required on the future web overview, derived from signed current with a small zero-current tolerance. Negative=discharging is hardware-confirmed; positive=charging still needs a capture. Unknown current and stale data will be shown explicitly. Friendly names will be stored as Batdog aliases; custom app names have not appeared in the captured advertisements or status packets.

After ESP32 reads finish and disconnect, turn phone Bluetooth back on and compare the same battery in the Redodo app in a separate session. Confirm SOC, voltage, current direction (if there is a known load/charge), cell values, and temperature. Testing a second battery helps identify hardware/protocol revisions. Do not change the electrical installation merely to test current direction.

If a read times out, keep its transcript and check distance, battery wake state, and phone-app ownership. The operation has bounded deadlines and cleans up the connection before another request. If cleanup cannot be confirmed, the firmware reports a fault and requires `reboot` before more BLE work rather than overlapping connections. Serial ping/status remains available throughout BLE work.

Current hardware testing also found intermittent connection-establishment failures. `--repeat` records independent attempts, not automatic retries, and the helper returns failure if any attempt fails even when other attempts contain valid samples. Keep those captures when assessing reliability. A two-second pause between attempts did not eliminate the failures; their cause is not yet established.

## Host checks without a board or SDK

```powershell
python -m unittest discover -s tests -v
python -m compileall -q tools tests
```

These check host flash-plan validation, serial/BLE capture handling, and Wi-Fi provisioning privacy, input byte/line bounds, and correlated responses. On Windows, they also exercise the PowerShell build wrapper with a simulated runtime, checking console/file output, stderr, failure exit codes, and log replacement. Pure C++ protocol tests run as part of the container build. Neither substitutes for real-battery comparisons or the physical ping/pong test.

## Troubleshooting and current verification limits

- The agent uses the SSH builder because direct wslc access remains denied. If SSH cannot connect, start the container from your normal terminal with `tools/build-container.ps1`, then retry the probe. See [docs/WSLC.md](docs/WSLC.md) for scoped recovery steps; changing sandbox settings is unnecessary.
- If COM4 is busy, close miniterm/other monitors and retry. If the board changed ports, use `device.py ports` and pass its new port explicitly.
- If the bootloader connection fails, try 115200 upload speed, a known USB data cable, and the board's BOOT/EN buttons as needed. No pin rewiring is part of this phase.
- Both generated locks now exist and were verified by a successful build/flash and host dependency check. Keep `tools/idf-image.lock.json` and `tools/host-requirements.lock.txt` with the source to reproduce this setup.

The phase-1 flash and serial evidence is saved locally in `build/ttgo-t8/flash-phase1.log`, `serial-phase1.log`, and `serial-phase1-power-cycle.log`. Build output is ignored by Git; the durable results and artifact fingerprint are recorded in [docs/NOTES.md](docs/NOTES.md).

Future deployment uses one-time USB Wi-Fi provisioning and retained credentials: normal use will need only a 5 V supply, with no attached computer or USB data connection. Wi-Fi, web UI, Pico rollout, protected OTA, periodic monitoring, MQTT, and C3 validation remain later work.
