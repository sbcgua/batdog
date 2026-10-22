# Resume checkpoint — 2026-10-18

Update 2026-10-20: the user has resumed. All four known batteries advertise in the new room. The newly nearby pair (including the previously unqueried nominal 50 Ah battery) each passed three telemetry reads on firmware 0.2.1, with responsive serial and normal disconnects. Their aliases/app suffixes, current volatile scan indices, and readings are in ignored docs/batteries.local.txt. Detailed results are in the latest NOTES.md section. The user also explicitly reopened wslc troubleshooting and requested a separate agent/direct conversation: see the user-visible task `WSLC access troubleshooting` (thread `01a15aaf-95f5-7c40-948b-37b19e67e96f`). Its final result is pending; docs/WSLC.md will hold findings if produced. The historical deferral/no-delegation statements below do not prohibit this specifically authorized task.

Latest checkpoint, 2026-10-20: the wslc task finished without a fix (MXC startup works; runtime still denied). docs/WSLC.md records the results, and a parent image-list probe still failed. No settings changed/restart needed; manual builds continue. Main work has started phase 3: 0.3.0 sources add `main/wifi_network.*`, `tools/wifi.py`, and provisioning host tests; 27 host tests pass. A user-run build is requested and pending. Do not flash the still-existing 0.2.1 artifact as though it were 0.3.0. Next: inspect the new build, fix any compile issue, flash, verify unconfigured boot, then have the user run the hidden-password Wi-Fi helper in their terminal. No network credentials should be put into this conversation or tool logs. Validate persistence, failed-auth recovery, and BLE coexistence before registry/HTTP work. The older checkpoint sections below are historical and superseded where they conflict.

Read this first when resuming, then consult [PLAN.md](PLAN.md) for the agreed design and [NOTES.md](NOTES.md) for detailed evidence. The user is taking a break and may disconnect the board. Do not start new hardware work until they resume.

## Where to start

The user agreed to proceed with **phase 3: persistent Wi-Fi provisioning, battery registration, and the HTTP monitor**. Implementation has not started. Begin with one-time USB serial Wi-Fi setup, credential persistence in NVS, and reconnect after reboot/power loss. Continue with the registry and web UI. Remaining protocol checks can continue alongside this work; do not restart the design discussion or repeat phase 1.

Phase 1 is complete. Phase 2 established working real-battery telemetry and is ready to support phase 3, with the remaining validation items below kept explicit. The latest firmware source and flashed image are **0.2.1**. There is no Wi-Fi provisioning, HTTP monitor, MQTT publisher, or OTA endpoint yet.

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
- **Agent wslc access is unavailable in the current sandbox; the user's normal terminal builds successfully.** WSL/MXC troubleshooting is explicitly deferred. Do not change sandbox settings, reinstall tools, or revisit that investigation unless asked. Ask the user to run necessary builds; the agent can inspect artifacts and flash/read COM4 directly.
- No subagents are requested. Work in this session without delegation unless the user asks otherwise.

Manual build (quoted forward slashes also avoid Git Bash backslash mangling):

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File "./tools/build.ps1"
```

Output goes to console and `build/ttgo-t8/build.log`, replaced each run. The helper runs native C++ protocol tests inside the pinned container, regenerates sdkconfig from checked-in defaults, and copies selected exact SDK headers/ATT sources to ignored `build/ttgo-t8/sdk-reference/`. Read that snapshot before guessing API changes from a newer SDK's web documentation.

```powershell
./.tools/venv/Scripts/python.exe ./tools/device.py ports
./.tools/venv/Scripts/python.exe ./tools/device.py flash --port COM4
./.tools/venv/Scripts/python.exe ./tools/device.py smoke --port COM4
```

Do not flash stale output after a failed build. Identify the generated image/version first. Keep COM4 ownership exclusive.

## Verified firmware/protocol results

- 0.2.1 app: 543,968 bytes, SHA-256 `a9345743a54025547da78ca19f50052c423215d97a31cef159ace998f2309d48`. Flash hashes, serial ping/parser recovery/reboot/port reopen passed. Phase 1 also passed a physical power cycle.
- Scan found four user-confirmed batteries; three were queried. No pairing/PIN was needed on those three. Later scans did not see the fourth.
- FFE0 service, FFE1 notifications/CCCD, FFE2 write. Only BMS telemetry command sent: `000004011355aa17` (0x13 status).
- **Keep peripheral/GATT-server support compiled in `sdkconfig.defaults`** although the application does not advertise. This SDK gates the handler for battery-initiated ATT MTU negotiation on that support. Disabling it dropped MTU requests and yielded empty payloads. With it enabled, MTU 131 negotiated and each successful read returned a valid 105-byte frame in one notification. Changing mbuf length measurement alone did not solve the issue.
- SOC 100/100/68% and voltages about 13.788/13.868/13.136 V matched the user's app at its one-decimal voltage precision. Four cells decoded and their sum matched pack voltage.
- Known discharge produced **-4.464 A**, then **-4.971 A** on one battery: **negative means discharging is hardware-confirmed**. Another battery still measured 0 A during the intended discharge test. Positive=charging agrees with the reference convention but has not been captured on hardware.
- Initial run: 10/13 reads succeeded in 1.5–2.2 seconds; three connection-establishment failures (reason 574) recovered cleanly. A two-second gap did not eliminate failures. Further discharge tests: 4/6 succeeded; two more connection failures recovered. Every concurrent serial ping passed. No telemetry timeout occurred once 0.2.1 established a connection.
- Add bounded transient connection retry/backoff during phase 3 while preserving confirmed cleanup and a responsive UI; do not conceal failed attempts or assume their cause. No automatic retry currently exists.
- Seventeen host tests last passed. Run with `.tools/venv/Scripts/python.exe -m unittest discover -s tests -v`; C++ tests run in the container. Documentation-only updates after those checks did not change firmware code.

Current code: `main/main.cpp` serial console, `main/battery_ble.*` single BLE worker, `main/redodo_protocol.*` SDK-independent framing/decoder, `tools/device.py` native flash/serial/capture helper. BLE results currently print structured serial lines; phase 3 needs a programmatic result/store path, rather than parsing the device's own console output. The existing worker rejects overlapping submissions as busy; extend coordination for registry/HTTP and future scheduling.

## Local battery reference and validation still outstanding

**Read `docs/batteries.local.txt` locally before asking the user about a particular battery.** It maps friendly app names, app-visible serial suffixes, physical/advertised identifiers, addresses, and readings. Ask using the friendly app name plus app-visible suffix; physical battery suffixes are not visible in the phone app. The user expressly requested this separate inventory be ignored by Git. Do not copy it into tracked docs or add it to Git.

The file and raw evidence under `build/` are intentionally local and will not follow a fresh clone. Preserve them separately if moving the workspace. Scan indices in the reference/captures are volatile; after reboot/flash/rescan, select by current scan identity rather than reusing an old index. All agent BLE operations are finished and serial connections closed; the user's phone Bluetooth/power setup may change during the break. Coordinate phone-app disconnection before a new ESP32 read.

Remaining checks: positive charging capture, numeric nonzero current agreement with the app, physical meaning/count of temperature slots, capacity/SOH/flag semantics, and sustained connection/memory behavior. Two temperature slots were nonzero but five slots must not be presented as five confirmed sensors. Raw SOH sometimes reads 101 and capacity fields exceed nominal capacity; keep them provisional. The current firmware JSON still conservatively marks samples/current sign provisional; update per-field verification during the next implementation, without implying all fields are confirmed.

Detailed evidence and historical failed hypotheses are in NOTES.md; the latest sections supersede earlier pending-build statements. No battery configuration/control write has been performed. User owns Git commits; at checkpoint HEAD was `4e0873e` (`phase 2 - wip`) with subsequent documentation edits uncommitted. Recheck Git status before working; do not discard user changes.
