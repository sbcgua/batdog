# Resume checkpoint - 2026-11-15

## Current task and revised roadmap

The user has revised the plan: stay on the existing TTGO T8 and refine the solution before another hardware target. The authoritative sequence is in [PLAN.md](PLAN.md):

1. **Next: interactive UI/UX development, using the implemented simulator.** At the user's explicit request, a delegated agent implemented `tools/dev_server.mjs`; focused checks and the existing HTTP checker pass. Start with `node tools/dev_server.mjs`, open `http://127.0.0.1:8080`, scan/add the four synthetic batteries: Idle 100%, Idle 50%, Discharging 80%, Charging 30%. No npm install. Each restart has an empty saved registry; browser reload retains process state. The actual `main/web/` assets are served directly and remain unchanged. [UI_DEV.md](UI_DEV.md) is the starting context for the separate UI/UX agent later. Do not repeat simulator implementation or start redesign until the user starts that separate work.
2. **Authenticated OTA on T8**, after UI refinement, without waiting for Pico. One USB bootstrap installs OTA-capable firmware and a rollback-enabled bootloader. Routine application/UI updates can then use Wi-Fi; USB remains for provisioning and recovery. HTTPS/certificate trust, password provisioning/recovery and TLS memory must be finalized/verified in that phase. Include useful bounded remote diagnostics. This agent's LAN socket restriction still applies to any upload helper.
3. **Periodic monitoring**, independent of an open browser, page-configurable roughly every 5-10 minutes, tolerant of individual failures. Five-minute default, 1-60 minute range and Off are recommendations pending user agreement. Use the existing queue, retain last good samples, show last attempt/outcome, last success and next due time. Revisit current fixed 60-second stale and 30-second page-load freshness policies to suit the interval.
4. **MQTT/HA decision**, proposed separately from periodic monitoring. User has no current HA installation or concrete broker consumer. Recommend deferring MQTT; HA can initially read cached HTTP JSON through its RESTful integration. MQTT adds push/discovery/multiple-consumer benefits and a broker. Neither a local page nor MQTT automatically supplies off-LAN access/history.
5. **Hardware last.** User now physically owns M5Stamp C3; LILYGO T-Display is another candidate for button-triggered battery summaries, exact variant undecided. Stamp Pico remains optional and is no longer the primary next target. No board implementation/flash is authorized by this planning turn.

The older request to wait for a revised plan has been satisfied. Do not follow old instructions to start Pico immediately after core monitoring. A user-requested `dev_server` agent implemented the simulator only; UI refinement remains for another session. Do not begin OTA while the separate UI phase is underway.

## Simulator checkpoint

Node 24+, built-ins only; one server file, no persistence, fake identities only, no ESP32 connection. Default loopback port 8080; `--port` and explicit `--host 0.0.0.0` are supported. Ctrl+C stops. `--fail-refresh` makes Demo Load refresh fail while retaining its initial successful sample for error/stale UI work. This is an opt-in fake scenario, not a real BLE test. Assets are read on every request, so edit/save/reload is sufficient. No browser environment branch, alternative page or asset duplication was added.

Focused check: `node tests/dev_server_test.mjs`; latest result under ignored `build/dev-server/result.json`. Covers exact assets/allowlist/headers, four samples, queued serialized jobs/dedup, scan generation, details/freshness/management, atomic invalid rename, body limit/errors, bounded history, failed-refresh retention, CLI/cwd/occupied-port handling and full process restart reset.

Root independently started the actual CLI and ran the existing `tools/check_http.py` against loopback: PASS, four candidates, maximum sampled GET latency 21.71 ms. Evidence: `build/ttgo-t8/http-check-20261115T185835338422Z.json` (firmware field is dev-simulator) and `build/dev-server/http-validation-20261115T185834549518Z.json` plus adjacent logs. Temporary simulator stopped. Actual browser/iPhone preview for this simulator is left to the user; no new browser pass is claimed. Existing main/web assets and browser fixture harness were unchanged, so the previous browser checkpoint below remains historical evidence. No build/flash/serial operation was needed.

## Validated device checkpoint

Firmware **0.3.2** is flashed to TTGO T8 v1.8. Last confirmed USB port **COM4**, CP210x USB serial **01C90909**, VID:PID `10C4:EA60`; enumerate before every device action because ports change. Last IP **192.168.14.38** is DHCP, not guaranteed. All prior serial sessions are closed. No device operation or builder probe was performed during the planning revision; recheck current reachability when needed.

Two actual registered batteries passed scan/register/read/Refresh all/details, rename/remove/re-add and standalone iPhone Safari use. Configuration survived software restart and a physical power cycle. One initial registration connection failure automatically retried and succeeded. Main flows, HTTP validation, request deduplication and brief Wi-Fi/BLE coexistence are verified. Synthetic five/ten-entry coverage is separate from physical two-pack web acceptance.

- All **53 Python host tests**, three native C++ suites (protocol, monitor policy, actual HTTP handlers with SDK seams), JS checks and the user-run Node/Edge browser fixture suite passed at the checkpoint.
- The first live HTTP check found a reset after a 513-byte rejected request. 0.3.2 fixes rejected-body response cleanup: bounded draining, ordinary HTTP errors complete normally, huge/slow requests remain bounded. The subsequent actual HTTP check passed 30 requests; 513 bytes returned 413, scan took 8363 ms and maximum status response was 311.04 ms. The agent cannot itself open LAN sockets (WinError 10013), so actual HTTP and headless browser checks were run by the user normally.
- Browser fixtures cover empty/five/ten views, cached/unknown/stale/error/activity, hostile names as text, detail/scan/add/rename/remove/freshness and mobile overflow. Desktop/mobile screenshots were inspected. These are synthetic results, not radio tests.
- Post-standalone status: Wi-Fi configured/connected, BLE initialized/synced/idle/not faulted, free heap 92620 bytes, minimum 87684 bytes. Short checkpoint measurements are not a sustained stability claim.

## Evidence and build identity

Ignored evidence under `build/ttgo-t8/`:

- `build-ssh-20261114T100333393272Z.log` and adjacent JSON/image-info/artifact manifest: successful build, native suites, source/image hashes.
- `flash-http-reject-20261114T100548419658Z.log`: all four flashed image hashes verified, no full/NVS erase.
- `serial-http-reject-smoke-20261114.log`: 20 tokenized pings, malformed-input recovery, reboot, reopen.
- `http-check-20261114T101035542364Z.json`: actual HTTP PASS. The earlier failed `http-check-20261114T095613243224Z.json` remains for history.
- `serial-web-registration-20261114T101421387143Z.jsonl`: successful registration reads, including retry recovery; negotiated MTU 131 and 105-byte frames.
- `registry-reboot-20261114.json`: registry loaded 2/10 and Wi-Fi reconnected after software reboot.
- `standalone-and-management-20261114.json`: user acceptance and independent post-return status.
- `validation-http-reject-20261114.json`: aggregate evidence; `validation-phase3-wifi-20261114.json` and dated Wi-Fi captures retain the prior provisioning/persistence/recovery/coexistence results.

Immutable browser archive: `build/web-tests/passed-20261114T103718603715Z/` contains result, desktop/mobile PNGs and source/evidence hash manifest. Latest short filenames under `build/web-tests/` can be overwritten by future runs.

Current image: **1138928 bytes**, SHA-256 `e28614c634e1adfa8e99562a3c30a632ae63bf0506f58e490c297107f0df84d0`, ESP-IDF v5.5.6, ESP32/4 MB/DIO/40 MHz, 42% of each OTA slot free. Two slots of `0x1e0000` bytes already exist; the OTA service and rollback boot validation do not yet exist. Last firmware sources still match that checkpoint; browser harness/docs changed subsequently.

## Architecture and constraints to preserve

C++ ESP-IDF, NimBLE single worker, typed results, bounded 24-job coordination and ten-entry persistent registry, cached RAM telemetry, plain embedded HTML/CSS/JS. `main/monitor_core.*` owns SDK-independent policy; `monitor_service.*` adapts NVS/results/JSON; `web_server.*` handles bounded HTTP; `main/web/` is the sole production asset source. Timer and later MQTT reuse this pipeline rather than parse serial logs or create another BLE worker. Registered means saved, not permanently BLE-connected.

Wi-Fi credentials are provisioned privately over USB with hidden host input and saved in NVS. No setup AP or web credential endpoint. Never request passwords in chat, put them in argv/logs/repo, or extract credentials from flash. NVS is not encrypted against physical extraction, as previously agreed. Monitoring is trusted-LAN HTTP without login. Only the known BMS status query is sent, never BMS settings/control. Firmware UI has no external CDN/framework dependency.

`docs/batteries.local.txt` is the user's **Git-ignored private inventory**. Read it before coordinating a particular battery; use friendly alias plus app-visible serial suffix when asking for phone-app checks. Never copy actual battery identities/mappings into tracked docs or synthetic fixtures. Close Redodo and temporarily disable phone Bluetooth in Settings before new ESP battery reads. Scan indices are volatile; select fresh identity after scanning. The local inventory and ignored build evidence need a separate backup when cloning/moving.

Keep GATT-server/peripheral support compiled even though the application is central/nonadvertising: in the pinned SDK it is required for the battery's incoming MTU negotiation. Disabling it caused empty reads. Negative current means discharge, confirmed on hardware. Positive charging/current scale, capacity/SOH semantics, temperature-slot meaning and raw status flags remain provisional. Some raw SOH/capacity values exceed nominal ranges; do not relabel them as calibrated health/capacity.

## Build and access workflow

Use the persistent restricted loopback SSH builder, not direct agent wslc. [WSLC.md](WSLC.md) has lifecycle/recovery. It accepts only exact probe/build operations; do not use it as an arbitrary shell or network proxy. Pinned SDK/image/tool locks remain authoritative.

```powershell
./.tools/venv/Scripts/python.exe tools/ssh_builder.py probe
./.tools/venv/Scripts/python.exe tools/ssh_builder.py build
```

The last authorization/build worked after the user ran `./tools/build-container.ps1 -Action AuthorizeAgent`. If stopped, the user starts the container in their normal terminal; if the existing key is rejected, the user authorizes it. No key rotation, Docker Desktop, SDK reinstall or sandbox change was required. Build output streams to console and dated Windows-visible `build/ttgo-t8/build-ssh*.log` plus JSON. Preserve full failed/successful logs; never flash stale output from a failed build. Identify app/version/hash before flashing.

Prefer SSH for manual builds too; old root-run build output is preserved under `build/history/legacy-root-20261022T200400322Z`. Do not alternate root-owned builds in the current output tree. Native host tools are in `.tools/venv`; no activation needed. Keep COM ownership exclusive and close serial before flash.

User-run hardware/browser checks (only when required by the active phase):

```powershell
./.tools/venv/Scripts/python.exe tools/device.py ports
./.tools/venv/Scripts/python.exe tools/check_http.py --url http://<device-ip>
node tests/web_smoke.mjs
```

Host regression suite: `./.tools/venv/Scripts/python.exe -m unittest discover -s tests -v`. SDK-native suites run with the builder. Node's existing browser harness uses built-ins and installed Edge with a disposable profile, no personal profile or disabled sandbox. Agent-context rendering is restricted; normal-terminal execution has passed.

## Remaining verification and ownership

Broader gaps: actual final failed BLE refresh retaining a sample/error through HTTP/UI, sustained memory/radio behavior, physical five/ten-pack operation, positive charging and numeric nonzero current agreement with the app, provisional protocol field meanings. Do not report policy/browser fixtures as hardware verification. Carry these through the next phases without inventing a new prerequisite board rollout.

The user owns Git staging/commits. Inspect status before changes; never unstage, discard or commit their work unasked. No machine-specific absolute paths or usernames in tracked docs (AGENTS.md). README documents current user commands, PLAN the roadmap, NOTES the durable architecture/evidence, and UI_DEV the separate UI task. The planning revision changed documentation; its subsequent simulator implementation added only the host server/test and documentation, leaving firmware/assets, builder access, hardware and secrets unchanged.
