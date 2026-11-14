# Resume checkpoint - 2026-11-14

Firmware **0.3.0 is flashed to the TTGO T8 on COM4**. Flash/serial smoke, private Wi-Fi setup, software-reboot persistence, and a user-confirmed physical power cycle all pass. The device restored the saved configuration and connected without re-provisioning after power loss. Software-reboot reconnection took 2.333 seconds after ready. Evidence: ignored wifi-reboot-20261114.json, wifi-power-cycle-20261114.json, and validation-phase3-wifi-20261114.json under build/ttgo-t8.

BLE/Wi-Fi coexistence tested: all four known batteries advertised (weak RSSI snapshots). The preferred pair returned five valid telemetry reads from six attempts. One initial connection failed, and subsequent requests recovered cleanly. All 34 sampled Wi-Fi states were connected; all 34 serial heartbeats replied. The mixed-result read batch intentionally returned nonzero and its failed attempt remains in evidence. BLE ended initialized=1 synced=1 busy=0 faulted=0; free_heap=120716 and heap_min=118624 bytes. These brief checks do not establish long-term stability. Updated per-battery identities/values are only in ignored docs/batteries.local.txt; scan indices remain volatile. Queries ended and COM4 is closed; the user may re-enable phone Bluetooth.

**Waiting for the user to run the remaining rejected-password recovery check:** `./.tools/venv/Scripts/python.exe tools/wifi.py check-recovery --port COM4 --wait 60`. This new host-only helper prompts for the known working password privately, obtains the current SSID from status, verifies those credentials, tests a generated wrong password, checks an authentication/handshake failure and serial responsiveness, then restores the verified credentials in a finally block and waits for reconnection. It suppresses raw serial traffic. Do not open COM4 while the user is running it. Do not request the password in chat. If the supplied initial password is wrong or the process/device is abruptly stopped, the user can rerun setup. All 51 host tests pass, including restoration on timeout, partial failure, and Ctrl+C. No firmware rebuild/flash is required for this host-helper addition.

**Builder access is restored.** Initially the SSH endpoint was reachable but rejected the existing agent key. After the user ran `./tools/build-container.ps1 -Action AuthorizeAgent`, the agent's probe passed (BATDOG_BUILDER_OK, builder, ESP-IDF v5.5.6). No key rotation or sandbox change was needed. Use the restricted loopback SSH workflow in WSLC.md; container lifecycle/authorization remains in the user's normal terminal. Probe after reconnecting.

Before flashing, all saved image hashes, current source hashes (including configuration/build helper), and native flash-plan checks matched the successful October build manifest. No rebuild or firmware-source change was necessary. Image: 1,048,784 bytes, SHA-256 `eb341f2cbfe0c3f73dfb1c5341e8bb36dbcc6489c0eed04d56213891241f8b69`, ESP32/4 MB/DIO/40 MHz, ESP-IDF v5.5.6. All 44 host tests and native C++ protocol tests passed at the build checkpoint. The dated October build manifest retains its historical not-flashed marker; today's separate hardware validation record supersedes it for device state.

Evidence: `build/ttgo-t8/flash-phase3-wifi-20261114T082952571210Z.log`, `serial-phase3-wifi-smoke-20261114.log`, and `validation-phase3-wifi-20261114.json`. The complete original build transcript is `build-ssh-20261022T200907230788Z.log`, with adjacent image/source hashes. These files are Git-ignored. Serial enumeration confirms the CP210x bridge is COM4 (USB serial 01C90909). Helpers default to COM4 and do not automatically follow port changes: enumerate before device work and pass the current port explicitly.

Next: inspect the user-run recovery-check result, confirm connected status after restoration, then continue with battery registration/shared telemetry results and the HTTP monitor. Registry and HTTP remain unimplemented; the agreed design is in PLAN.md. The remaining positive-charging/provisional-field/long-term protocol checks stay explicit alongside that work.

Build compatibility: builder-owned writable SDK bookkeeping links to pinned binaries; process-local Git trust covers the exact SDK repositories. Legacy root-owned output remains preserved in `build/history/legacy-root-20261022T200400322Z`. Prefer SSH for user builds too; do not alternate root-run builds in the active output tree. Optional Wi-Fi IRAM speed optimizations are disabled so Wi-Fi and BLE fit together. See [PLAN.md](PLAN.md), [NOTES.md](NOTES.md), and [WSLC.md](WSLC.md) for the agreed design, detailed evidence, and builder recovery.

## Where to start

The user agreed to **phase 3: persistent Wi-Fi provisioning, battery registration, and the HTTP monitor**. The Wi-Fi increment has compiled as 0.3.0; perform the hardware checks above, then continue with the registry and web UI. Remaining protocol checks can continue alongside this work; do not restart the design discussion or repeat phase 1.

Phase 1 is complete. Phase 2 established working real-battery telemetry and is ready to support phase 3, with the remaining validation items below kept explicit. The latest source/built/flashed image is **0.3.0**. Serial smoke, private interactive Wi-Fi setup, LAN connection, and saved-credential reconnection after software reboot pass. Physical power-loss persistence and brief BLE/Wi-Fi coexistence checks now pass, with one recoverable BLE connection failure. Failed-authentication recovery is awaiting the user-run host helper. HTTP, MQTT publishing, and OTA endpoints remain later work.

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
