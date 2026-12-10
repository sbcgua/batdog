# Resume checkpoint - 2026-12-10

## Compact handoff for the next discussion

- **Next task: discuss accumulated analytics directly on the device.** The user has several feature requests to explain first. Wait for those requests; no analytics implementation, metrics, retention, persistence or UI design has been agreed.
- **Decision: postpone MQTT/Home Assistant.** The user has no active installation. Do not implement an integration or make analytics depend on a broker/HA. Hardware selection remains later.
- **Accepted baseline:** TTGO T8, firmware 0.5.0; compact UI, authenticated OTA and configurable periodic monitoring. The user reports approximately 24 hours of normal operation without issues. Four batteries are registered; the last configured interval was five minutes (1-60 minutes and Off supported).
- **Relevant architecture:** C++/ESP-IDF v5.5.6, one BLE worker/queue, cached RAM telemetry, persistent registry/settings, embedded plain HTML/CSS/JS. No accumulated analytics or persistent sample history exists yet. The verified device has 4 MB flash and dual OTA slots; any analytics storage choice needs an explicit budget after requirements are known.
- **Development:** build through the restricted loopback SSH builder; USB was last COM4 and remains a deployment/debug route. A pinned HTTPS upload helper works from the user's normal terminal; agent LAN sockets are restricted. Enumerate before a device action. No device action is needed for the feature discussion.
- **Preserve:** user-owned Git staging/commits, private battery inventory, credentials and existing behavior. Never put personal absolute paths or battery identity mappings into tracked docs. Older OTA failure/rollback and measured reliability/protocol gaps remain documented below.

## Current task and revised roadmap

**Latest acceptance, 2026-12-10:** The user reports that the 0.5.0 monitor worked for approximately 24 hours with no issues noticed. Periodic monitoring is accepted for normal use. This is user-reported operational evidence without a new uptime/heap trace; OTA interruption/rollback, longer measured mixed-result stability and protocol-field verification remain tracked separately. The user has now explicitly postponed MQTT/Home Assistant and requests discussion of accumulated on-device analytics before implementation. Hardware selection remains later. No fresh device connection, build, flash or test run was performed for this documentation update.

The user has revised the plan: stay on the existing TTGO T8 and refine the solution before another hardware target. The authoritative sequence is in [PLAN.md](PLAN.md):

1. **Compact UI accepted on T8.** The user confirmed the new cards/details UI after the USB deployment of the December compact assets. The simulator and browser fixtures remain available for future UI work.
2. **Authenticated OTA baseline accepted on T8.** Firmware 0.4.0 and the rollback-enabled bootloader are installed over USB. The user explicitly authorized supporting USB and Wi-Fi updates, including a host upload command. `tools/ota.py` implements private USB password/certificate enrollment, pinned HTTPS status/upload, trust export and OTA-only credential removal. The user completed setup and supplied a successful real HTTPS upload result: firmware 0.4.0 booted and confirmed in `ota_1` with the expected digest. Free/minimum heap reported 52,012/46,672 bytes. Evidence: `build/ttgo-t8/ota-user-upload-20261210.json`. The upload command now reports transfer progress and validation/restart/boot stages. Physical interruption/rollback and concurrent TLS/BLE memory validation remain pending. Agent LAN sockets remain blocked; never use the builder as a proxy. See [OTA.md](OTA.md). The user explicitly authorized proceeding to periodic monitoring while retaining those broader OTA validation gaps.
3. **Periodic monitoring accepted on T8 (0.5.0).** The user approved a saved five-minute default, 1-60 minute range and Off. Timer/manual work shares the existing queue, due batches never overlap, missed time does not create catch-up work, and failures retain last-good samples while other batteries proceed. Settings use a separate `interval_min` NVS key without changing registry v1 or the OTA identity. Startup queues checks after five seconds; next due is relative to each completed attempt. Scheduled page loads use the cache; Off preserves the old one-time 30-second freshness request. Stale age is interval plus one minute (Off: 60 seconds). UI controls sit below the cards; details expose last check/outcome and cards show next-check countdowns. Native core/adapter tests, simulator tests and Edge empty/four/five/ten fixtures pass. Firmware 0.5.0 is deployed on COM4. Off and a one-minute interval survived restart; four registered batteries read successfully and two were observed completing another timer-driven check during the bounded run. Five-minute checks were restored. Wi-Fi, OTA readiness and the enrolled certificate pin were preserved. The user subsequently confirmed the real monitor works after approximately 24 hours with no issues noticed; longer measured mixed-result radio/memory observation remains open.
4. **Current: accumulated on-device analytics requirements discussion.** The user wants to add analytics directly on the T8 and will supply several feature requests. Scope, metrics, history/retention, persistence, time handling and UI are not decided; discuss before implementation. MQTT/Home Assistant is explicitly postponed because the user has no active installation. Revisit integration only if the user requests it; analytics must not require HA or a broker.
5. **Hardware last.** User now physically owns M5Stamp C3; LILYGO T-Display is another candidate for button-triggered battery summaries, exact variant undecided. Stamp Pico remains optional and is no longer the primary next target. No board implementation/flash is authorized by this planning turn.

The older request to wait for a revised plan has been satisfied. Do not follow old instructions to start Pico immediately after core monitoring. The compact UI phase is complete and user-accepted. The user has authorized both the OTA and subsequent periodic-monitoring phases; the older instruction to hold OTA during UI work is superseded.

## Simulator checkpoint

Node 24+, built-ins only; one server file, no persistence, fake identities only, no ESP32 connection. Default loopback port 8080; `--port` and explicit `--host 0.0.0.0` are supported. Ctrl+C stops. `--fail-refresh` makes Demo Load refresh fail while retaining its initial successful sample for error/stale UI work. This is an opt-in fake scenario, not a real BLE test. Assets are read on every request, so edit/save/reload is sufficient. No browser environment branch, alternative page or asset duplication was added.

Focused check: `node tests/dev_server_test.mjs`; latest result under ignored `build/dev-server/result.json`. Covers exact assets/allowlist/headers, four samples, queued serialized jobs/dedup, scan generation, details/freshness/management, atomic invalid rename, body limit/errors, bounded history, failed-refresh retention, CLI/cwd/occupied-port handling and full process restart reset.

At the November simulator checkpoint, the CLI passed `tools/check_http.py` against loopback with four candidates and maximum sampled GET latency of 21.71 ms. Evidence is in `build/ttgo-t8/http-check-20261115T185835338422Z.json` and `build/dev-server/http-validation-20261115T185834549518Z.json`. For the December layout check, see `build/web-tests/result.json` and the `compact-4-*.png` screenshots. Current periodic hardware evidence is listed below; older 0.3.2 evidence remains historical.

## Validated device checkpoint

Firmware **0.5.0** is flashed to the existing TTGO T8 and has passed serial smoke and bounded periodic monitoring checks. Current USB port is **COM4**; enumerate before future actions because ports can change. Wi-Fi is connected and the existing OTA identity is configured, serving HTTPS and matches the saved host certificate pin. All serial sessions are closed. The final interval is five minutes with four saved registrations. The agent issued no HTTP or explicit battery refresh requests during the timed hardware observation.

Two actual registered batteries passed scan/register/read/Refresh all/details, rename/remove/re-add and standalone iPhone Safari use. Configuration survived software restart and a physical power cycle. One initial registration connection failure automatically retried and succeeded. Main flows, HTTP validation, request deduplication and brief Wi-Fi/BLE coexistence are verified. Synthetic five/ten-entry coverage is separate from physical two-pack web acceptance.

- All **53 Python host tests**, three native C++ suites (protocol, monitor policy, actual HTTP handlers with SDK seams), JS checks and the user-run Node/Edge browser fixture suite passed at the checkpoint.
- The first live HTTP check found a reset after a 513-byte rejected request. 0.3.2 fixes rejected-body response cleanup: bounded draining, ordinary HTTP errors complete normally, huge/slow requests remain bounded. The subsequent actual HTTP check passed 30 requests; 513 bytes returned 413, scan took 8363 ms and maximum status response was 311.04 ms. The agent cannot itself open LAN sockets (WinError 10013), so actual HTTP and headless browser checks were run by the user normally.
- Browser fixtures cover empty/five/ten views, cached/unknown/stale/error/activity, hostile names as text, detail/scan/add/rename/remove/freshness and mobile overflow. Desktop/mobile screenshots were inspected. These are synthetic results, not radio tests.
- Post-standalone status: Wi-Fi configured/connected, BLE initialized/synced/idle/not faulted, free heap 92620 bytes, minimum 87684 bytes. Short checkpoint measurements are not a sustained stability claim.

## Evidence and build identity

Current periodic evidence: `build/ttgo-t8/periodic-20261210.json` records the successful build/image/source hashes, flash, retained OTA pin and aggregate validation. The image is 1,240,896 bytes with 37% of each slot free, SHA-256 `761066baa184b15da1f371720c8e40bb44fcd13ccb7e796947c57469575838b7`. `periodic-hardware-20261210.json` records Off and one-minute restart persistence, real reads and repeat timing, and restoration to five minutes; `periodic-events-20261210.jsonl` retains indexed diagnostics. `serial-periodic-20261210.log` records 20 pings/parser recovery/reboot/reopen. Six native suites, 62 Python tests, the simulator suite and Edge empty/four/five/ten fixtures pass. `build/web-tests/periodic-passed-20261210/` archives the passing browser result, screenshots and exact source hashes. The default restricted browser run timed out; the existing harness passed in an approved normal process using its disposable profile, with no browser sandbox bypass or persistent permission change.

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

The preceding 0.4.0 OTA baseline image/run/hash and deployment evidence are recorded in ignored `build/ttgo-t8/ota-baseline-final-20261209.json`. The image fits the unchanged two-slot layout with 37% free. `serial-ota-baseline-final-20261209.log` records 20 pings, parser recovery, reboot/reopen, four saved batteries and 0.4.0 readiness. `ota-enrollment-20261209.json` records temporary private USB enrollment, HTTPS startup at roughly 80 KB free heap (before any TLS client), removal of that test identity, and normal Wi-Fi/BLE afterward. The test password/private key were not logged or saved. At the end of that USB baseline trial HTTPS was unconfigured. The user subsequently completed setup and confirmed a successful HTTPS deployment, as recorded above. Five native suites and all 61 host tests pass; local TLS client tests use a synthetic server. Actual device TLS handshake/upload and boot confirmation subsequently passed in the user terminal. Physical interruption/rollback and concurrent TLS/BLE memory acceptance remain pending.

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

Host regression suite: `./.tools/venv/Scripts/python.exe -m unittest discover -s tests -v`. SDK-native suites run with the builder. Node's existing browser harness uses built-ins and installed Edge with a disposable profile, no personal profile or disabled sandbox. The default agent renderer remains restricted; the existing fixture harness passed in an approved normal process for the periodic increment.

## Remaining verification and ownership

Broader gaps: actual final failed BLE refresh retaining a sample/error through HTTP/UI, longer instrumented mixed-result memory/radio behavior, physical five/ten-pack operation, positive charging and numeric nonzero current agreement with the app, provisional protocol field meanings. The approximately 24-hour user report supports operational acceptance but supplies no new heap trend, reset count or specific failure-recovery measurement. OTA interruption/failed-startup rollback and concurrent TLS/BLE peak memory also remain open. Do not report policy/browser fixtures as hardware verification. Carry these through the next phases without inventing a new prerequisite board rollout.

The user owns Git staging/commits. Inspect status before changes; never unstage, discard or commit their work unasked. No machine-specific absolute paths or usernames in tracked docs (AGENTS.md). README documents current user commands, PLAN the roadmap, NOTES the durable architecture/evidence, and UI_DEV the separate UI task. The planning revision changed documentation; its subsequent simulator implementation added only the host server/test and documentation, leaving firmware/assets, builder access, hardware and secrets unchanged.
