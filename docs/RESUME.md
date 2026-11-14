# Resume checkpoint - 2026-11-14

Firmware **0.3.2 is now flashed to the TTGO T8 on COM4**. It fixes the rejected-body HTTP lifecycle issue found by the user's first live web check. All four flash hashes, serial smoke (20 pings/parser recovery/reboot/port reopen), and saved Wi-Fi reconnection pass. COM4 is closed. The device is connected at its previous LAN IP and reports HTTP ready on port 80. No battery registry or credential erase was performed.

**Waiting for the user to rerun tools/check_http.py on 0.3.2.** They confirmed the page opens and scanning is responsive, without adding batteries. Their previous checker evidence http-check-20261114T095613243224Z.json records successful assets/state/404/403/415 checks, then WinError 10054 at the following 513-byte request (expected 413). The firmware returned ESP_FAIL after sending errors while rejected request data remained unread; SDK source confirms this bypasses normal request cleanup and immediately closes the socket. The fix drains small rejected bodies (up to 4096 bytes, shared receive deadline) and returns ESP_OK after successfully sending ordinary HTTP errors. Excessive, slow, or incomplete bodies still close within bounds. Actual TCP behavior after the fix awaits the user's rerun; native handler tests verify consumption/lifecycle, not a physical network exchange.

Run requested from the user's normal terminal: `./.tools/venv/Scripts/python.exe tools/check_http.py --url http://192.168.14.38`. The helper now records the failing request before opening the socket, including case/method/body length/expected status and any transport error. It must still fail a reset rather than accepting it as HTTP 413. Direct agent LAN access remains denied by WinError 10013; do not change sandbox policy or bypass this restriction to test the device.

A separate earlier question asked the user to close Redodo and turn iPhone Bluetooth off again for real registration/read tests. No readiness reply has arrived for that question yet. COM4 is closed. A scan is safe without exclusive phone disconnection, but coordinate before real reads. Registration/rename/remove, cache/error behavior over HTTP, registry reboot/power persistence, iPhone Safari, and standalone-power acceptance remain unverified. No batteries have yet been registered in 0.3.1 by the agent. Use the ignored local inventory to select only the user's known batteries and their friendly/app-suffix names.

**Tests:** all 53 Python host tests pass, including checker reset diagnostics and correct error-response handling. Three native C++ suites pass inside the actual SDK build: protocol, monitor policy, and the actual HTTP handler source linked to pinned cJSON with SDK I/O seams. HTTP tests cover 512/513-byte boundaries, fragmented body consumption, ordinary error completion, header/JSON rejection, and bounded excessive/slow/incomplete requests. Monitor tests exercise five/ten fixtures, duplicate requests, unknown samples after restart, stale data retention on failures, storage failure, registry capacity/reservations, bounded retries/fairness, labels/address validation, and signed-current activity. JS syntax passes. tests/web_smoke.mjs is an optional Node 24+/Microsoft Edge fixture harness for empty/five/ten views and UI interactions, but it has NOT passed here: browser metadata responds while page/renderer commands time out. Separate ignored profiles/logs are under build/web-tests; no personal browser profile was used and no browser/tool sandbox was disabled. Run it from the normal terminal if needed; do not claim desktop/mobile browser verification from the native policy fixtures.

**Wi-Fi increment (0.3.0) verified before the update:** private setup, software reboot and physical power-loss persistence, rejected-password recovery (user observed reason 15, three serial checks, restored credentials/PASS), and brief BLE coexistence (five valid reads/six attempts; all 34 Wi-Fi observations/heartbeats passed). The agent independently confirmed restored connection. Exact battery values/aliases/addresses stay in ignored docs/batteries.local.txt. Positive charging/provisional fields and sustained radio/memory stability remain separate outstanding checks.

**Builder access is restored.** Initially the SSH endpoint was reachable but rejected the existing agent key. After the user ran `./tools/build-container.ps1 -Action AuthorizeAgent`, the agent's probe passed (BATDOG_BUILDER_OK, builder, ESP-IDF v5.5.6). No key rotation or sandbox change was needed. Use the restricted loopback SSH workflow in WSLC.md; container lifecycle/authorization remains in the user's normal terminal. Probe after reconnecting.

**Build/evidence:** build-ssh-20261114T100333393272Z.log plus adjacent image-info/artifact/source-hash manifest. App: 1138928 bytes, SHA-256 `e28614c634e1adfa8e99562a3c30a632ae63bf0506f58e490c297107f0df84d0`, ESP-IDF v5.5.6, ESP32/4 MB/DIO/40 MHz, 42% OTA-slot free. Flash: flash-http-reject-20261114T100548419658Z.log; smoke: serial-http-reject-smoke-20261114.log; current validation: validation-http-reject-20261114.json. All are under ignored build/ttgo-t8. Source hashes still match the built image. Prior 0.3.1 results remain historical in NOTES.md and their dated evidence files. The user has staged earlier implementation changes; preserve their index, do not unstage/rewrite/commit their work.

Next: inspect the user's HTTP check output and fix any actual API issue, then test registration/read/rename/remove and persistence with the known pair, duplicate refreshes and error/stale display, browser layouts and standalone power. README has operation/build/manual-check commands. Continue phase 3 without restarting design or changing sandbox policy; MQTT/OTA/other boards remain later.

Build compatibility: builder-owned writable SDK bookkeeping links to pinned binaries; process-local Git trust covers the exact SDK repositories. Legacy root-owned output remains preserved in `build/history/legacy-root-20261022T200400322Z`. Prefer SSH for user builds too; do not alternate root-run builds in the active output tree. Optional Wi-Fi IRAM speed optimizations are disabled so Wi-Fi and BLE fit together. See [PLAN.md](PLAN.md), [NOTES.md](NOTES.md), and [WSLC.md](WSLC.md) for the agreed design, detailed evidence, and builder recovery.

## Where to start

The user agreed to **phase 3: persistent Wi-Fi provisioning, battery registration, and the HTTP monitor**. The Wi-Fi increment is verified and the 0.3.1 registry/web increment is flashed; continue its validation above. Remaining protocol checks can continue alongside this work; do not restart the design discussion or repeat phase 1.

Phase 1 is complete. Phase 2 established working real-battery telemetry and is ready to support phase 3, with the remaining validation items below kept explicit. The latest source/built/flashed image is **0.3.2**. Serial smoke, private interactive Wi-Fi setup, LAN connection, and saved-credential reconnection after software reboot pass. Physical power-loss persistence and brief BLE/Wi-Fi coexistence checks now pass, with one recoverable BLE connection failure. Failed-authentication recovery passed before the 0.3.1 update; HTTP/registry acceptance checks are pending as above. HTTP is implemented and under validation; MQTT publishing and OTA remain later work.

## Confirmed design and scope

- C++ / ESP-IDF; ESP-NimBLE; ESP-IDF HTTP server and NVS. Embedded responsive plain HTML/CSS/JavaScript, no CDN/frontend build requirement.
- Target at least five registered batteries, design for ten. One BLE connection/operation at a time. Show cached readings immediately, age and errors, Refresh all/per battery, add/rename/remove, and details.
- Overview must include **Charging / Discharging / Idle**, derived from signed current with a small zero deadband. Missing current is Unknown; retained stale activity must be marked. Enabled charge/discharge switches are not proof of actual flow.
- Persist editable friendly battery aliases separately from advertised identities. The Redodo custom names were not exposed in the advertisements/status frames captured so far.
- USB serial Wi-Fi provisioning with hidden password input and no password echo, command-line argument, or serial transcript exposure. NVS survives reboot and ordinary updates; no automatic full erase or setup hotspot. Normal operation needs only standalone 5 V power.
- Trusted-LAN HTTP without a monitor login. No battery settings/control commands. OTA is a later, password-protected phase after core functionality; two OTA slots are already reserved. MQTT/periodic polling, Pico rollout, and C3 validation remain later work.
- Shared worker/store/operation coordination must serve HTTP refreshes and future timer/MQTT work. HTTP handlers must remain responsive while BLE times out. Deduplicate requests and bound queue/retries.

## Hardware and development environment

- Workspace: `$HOME/Documents/devs/infrastructure/batdog`; Windows 11, PowerShell; user sometimes uses Git Bash.
- Current board: TTGO T8 v1.8, previously COM4, CP210x USB bridge. Measured ESP32-D0WD revision 1.0, two cores, 4 MB flash, 40 MHz crystal, default CPU 160 MHz, no required PSRAM. Recheck the port after reconnecting.
- Later board is **M5Stack Stamp Pico v1.0**; user has a USB-to-TTL programmer. C3 is future hardware, not yet owned. Neither later target is hardware-validated.
- Builds use `espressif/idf:v5.5.6`, pinned by `tools/idf-image.lock.json`. Native Windows tools use `.tools/venv`, esptool 5.1.0 and pyserial 3.5, with a dependency lock.
- **Agent SSH builds are verified; direct wslc access remains denied.** Use the running restricted builder, without changing sandbox settings or reinstalling tools. Ask the user only for container lifecycle/authorization when necessary. The agent can inspect artifacts and flash/read COM4 directly.
- No subagents are requested. Work in this session without delegation unless the user asks otherwise.

Preferred build (user and agent, from this checkout):

```powershell
./.tools/venv/Scripts/python.exe tools/ssh_builder.py probe
./.tools/venv/Scripts/python.exe tools/ssh_builder.py build
```

If the builder is stopped, ask the user to run `tools/build-container.ps1` in their normal terminal. Output streams to console and `build/ttgo-t8/build-ssh.log`; dated logs and run metadata are retained automatically. The helper runs native C++ protocol tests inside the pinned container, regenerates sdkconfig from checked-in defaults, and copies selected exact SDK headers/ATT sources to ignored `build/ttgo-t8/sdk-reference/`. Read that snapshot before guessing API changes from a newer SDK's web documentation.

```powershell
./.tools/venv/Scripts/python.exe ./tools/device.py ports
./.tools/venv/Scripts/python.exe ./tools/device.py flash --port COM4
./.tools/venv/Scripts/python.exe ./tools/device.py smoke --port COM4
```

Do not flash stale output after a failed build. Identify the generated image/version first. Keep COM4 ownership exclusive.

## Verified firmware/protocol results

- 0.2.1 app: 543,968 bytes, SHA-256 `a9345743a54025547da78ca19f50052c423215d97a31cef159ace998f2309d48`. Flash hashes, serial ping/parser recovery/reboot/port reopen passed. Phase 1 also passed a physical power cycle.
- All four user-confirmed batteries have returned telemetry without pairing/PIN. The preferred nearby pair each passed three reads on 2026-10-20; consult the local reference and obtain fresh scan indices after reboot.
- FFE0 service, FFE1 notifications/CCCD, FFE2 write. Only BMS telemetry command sent: `000004011355aa17` (0x13 status).
- **Keep peripheral/GATT-server support compiled in `sdkconfig.defaults`** although the application does not advertise. This SDK gates the handler for battery-initiated ATT MTU negotiation on that support. Disabling it dropped MTU requests and yielded empty payloads. With it enabled, MTU 131 negotiated and each successful read returned a valid 105-byte frame in one notification. Changing mbuf length measurement alone did not solve the issue.
- SOC 100/100/68% and voltages about 13.788/13.868/13.136 V matched the user's app at its one-decimal voltage precision. Four cells decoded and their sum matched pack voltage.
- Known discharge produced **-4.464 A**, then **-4.971 A** on one battery: **negative means discharging is hardware-confirmed**. Another battery still measured 0 A during the intended discharge test. Positive=charging agrees with the reference convention but has not been captured on hardware.
- Initial run: 10/13 reads succeeded in 1.5–2.2 seconds; three connection-establishment failures (reason 574) recovered cleanly. A two-second gap did not eliminate failures. Further discharge tests: 4/6 succeeded; two more connection failures recovered. Every concurrent serial ping passed. No telemetry timeout occurred once 0.2.1 established a connection.
- Add bounded transient connection retry/backoff during phase 3 while preserving confirmed cleanup and a responsive UI; do not conceal failed attempts or assume their cause. No automatic retry currently exists.
- All 51 host tests passed on 2026-11-14, including seven new recovery/privacy/cleanup cases. Python compileall and git diff --check passed. Run the full suite with `.tools/venv/Scripts/python.exe -m unittest discover -s tests -v`; C++ protocol tests passed in the original 0.3.0 container build. No firmware source changed for this hardware validation.

Current code: `main/main.cpp` serial console, `main/battery_ble.*` single BLE worker, `main/redodo_protocol.*` SDK-independent framing/decoder, `tools/device.py` native flash/serial/capture helper. BLE results currently print structured serial lines; phase 3 needs a programmatic result/store path, rather than parsing the device's own console output. The existing worker rejects overlapping submissions as busy; extend coordination for registry/HTTP and future scheduling.

## Local battery reference and validation still outstanding

**Read `docs/batteries.local.txt` locally before asking the user about a particular battery.** It maps friendly app names, app-visible serial suffixes, physical/advertised identifiers, addresses, and readings. Ask using the friendly app name plus app-visible suffix; physical battery suffixes are not visible in the phone app. The user expressly requested this separate inventory be ignored by Git. Do not copy it into tracked docs or add it to Git.

The file and raw evidence under `build/` are intentionally local and will not follow a fresh clone. Preserve them separately if moving the workspace. Scan indices in the reference/captures are volatile; after reboot/flash/rescan, select by current scan identity rather than reusing an old index. All agent BLE operations are finished and serial connections closed; the user's phone Bluetooth/power setup may change during the break. Coordinate phone-app disconnection before a new ESP32 read.

Remaining checks: positive charging capture, numeric nonzero current agreement with the app, physical meaning/count of temperature slots, capacity/SOH/flag semantics, and sustained connection/memory behavior. Two temperature slots were nonzero but five slots must not be presented as five confirmed sensors. Raw SOH sometimes reads 101 and capacity fields exceed nominal capacity; keep them provisional. The current firmware JSON still conservatively marks samples/current sign provisional; update per-field verification during the next implementation, without implying all fields are confirmed.

Detailed evidence and historical failed hypotheses are in NOTES.md; the latest sections supersede earlier pending-build statements. No battery configuration/control write has been performed. User owns Git commits; at checkpoint HEAD was `4e0873e` (`phase 2 - wip`) with subsequent documentation edits uncommitted. Recheck Git status before working; do not discard user changes.
