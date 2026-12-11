# UI development server and interactive refinement handoff

Prepared 0.6.2: details show signed watts, computed locally from the displayed sample's voltage/current, with one decimal and no new API fields. Fresh charging/discharging current uses green/red text in both themes; idle/stale/offline is neutral. Edge fixtures cover positive/negative/zero/missing watts, suppression of negative zero, both color themes and existing layouts. The firmware builds with eight native suites passing; authenticated OTA upload is pending.

Prepared 0.6.1 revision, 2026-12-11: cards show current and a one-decimal hours-to-full/empty estimate, without voltage or extra detail/history fetches. Offline header text is removed; circle color, accessible status and tooltip remain. Discharge-session help moves to a compact focus/hover/tap question mark; focus survives detail updates. Edge fixtures pass the current/ETA fields, stale/offline hiding, help behavior and one-line label; four cards still fit at 320x568, 390x650 and 1280x720. The build and other suites pass. B1 (winged puppy) is now selected and embedded as a 6771-byte multi-size favicon; A2 remains as the retained alternative. The simulator and fixtures serve the actual icon, and Edge decodes it successfully. Retained originals, comparison and prompts are under design/favicon-options/. The user subsequently reported successful OTA and working mDNS/NTP after router changes. COM remains disconnected. Minimum-SOC dates use the browser default locale/timezone through bare toLocaleString(); the reported US formatting is under discussion, with no formatter change made.

Analytics increment, 2026-12-10: the approved 0.6.0 work adds a Canvas SOC chart and minimum/session/estimate values near the top of battery details. Cards are unchanged. The simulator models RAM history, smoothing and session/gap behavior in `tools/analytics.mjs`, imported by the server; both use Node built-ins only. Eight simulator check groups and updated Edge fixtures pass, including detail screenshots at 320/390/1280px, calendar/relative minima, both estimate directions, empty history and stale/offline estimates. Firmware 0.6.0 is deployed; the actual device detail/chart rendered in Edge at 390px without overflow or runtime errors. User review and same-LAN naming remain; see [ANALYTICS.md](ANALYTICS.md). Older task-scope restrictions below describe the completed standalone simulator task, not a prohibition on this user-approved firmware increment.

Status, 2026-12-10. Periodic monitoring adds the Automatic checks interval/Off controls and next-check countdowns. The simulator matches this API and schedules reads even without page polling; simulator restarts reset its interval to five minutes as well as clearing batteries. The compact layout and settings flows pass the updated Edge fixture suite. The compact UI was accepted on the physical T8 before this monitoring increment.

Previous layout checkpoint, 2026-12-09. Compact battery cards are implemented in the firmware web assets and available on reload in the simulator. The desktop overview uses two columns and the narrow view uses one. Tap anywhere on a card to open details with Refresh, Rename, Remove, and Close. The connection indicator opens monitor status, and a divider separates Nearby batteries from the saved fleet. The cards show reading age and errors and label stale activity as “last observed.” Idle uses slate, Charging green, Discharging blue, and stale samples amber.

The simulator API/CLI suite and Edge browser fixtures pass. Edge fits four cards and the footer at 320 × 568, 390 × 650, and 1280 × 720 with discovery and activity closed. An isolated simulator run in Edge also passed scan/add for all four demos, details, rename, remove, and a failed refresh that kept the last SOC visible. Evidence is in `build/web-tests/simulator-compact-result.json`. The compact UI was subsequently built, deployed and user-accepted on the T8. The user also accepted the 0.5.0 monitor after approximately 24 hours of operation. That report does not identify the browser used or establish a separate iPhone-specific result for the new controls. See [PLAN.md](PLAN.md) and [RESUME.md](RESUME.md).

## Start here

```powershell
node tools/dev_server.mjs
```

Open `http://127.0.0.1:8080`, choose Add battery, then scan/add the four demos. Edit `main/web/` and reload. Ctrl+C stops; restarting clears the saved registry, while browser reload keeps process state. Node 24+, no npm install or ESP32 required. `--port 8081` changes the port; explicit `--host 0.0.0.0` allows a same-LAN iPhone preview using the PC's LAN IP, subject to its firewall.

`node tests/dev_server_test.mjs` verifies actual server assets/API, async jobs/dedup, all four readings, details/freshness/management, atomic invalid-rename rejection, HTTP errors, bounded history, CLI arguments/occupied port/cwd independence, shutdown/restart reset, and the optional retained-error scenario. Latest ignored result: `build/dev-server/result.json`. This does not claim browser layout, physical BLE or iPhone validation for the simulator. The existing browser fixture suite remains a separate check. The periodic increment also tests interval/Off settings, background scheduling without HTTP polling, manual sharing and failed-read retention; all state, including interval settings, resets on a simulator process restart.

## Goal and scope

Let the user edit and try the actual ESP32 monitor pages without repeatedly compiling/flashing. The implemented small device API serves the exact same HTML/CSS/JavaScript as firmware. Next refine the UI with the user, keeping laptop browsers and iPhone Safari in scope.

Work on the T8's existing web interface. Do not implement OTA, periodic monitoring, MQTT, a display, or another hardware target in this task. No device connection, battery access, real credentials or container build is needed to start. Do not flash hardware while experimenting; the final accepted UI gets a separate T8 build/check.

## Deliverable and startup

- Implemented as `tools/dev_server.mjs` with its analytics model in `tools/analytics.mjs`, using only Node.js built-ins. Node 24 is already the baseline for the existing optional browser harness. No npm packages, framework, asset bundler or install step.
- Invocation: `node tools/dev_server.mjs`. Default `http://127.0.0.1:8080`; `--port` and explicit `--host` support other ports/LAN preview. Occupied ports and invalid arguments produce a clear error/nonzero exit. `--help` lists options; startup prints the address and Ctrl+C instruction.
- Resolve files relative to the script/repository, independent of shell cwd. Serve only an explicit web asset allowlist from `main/web/`, never arbitrary repository paths. Read assets per request with no-store caching so save + browser reload picks up changes. A live-reload system is unnecessary.
- Match device asset URLs, MIME types and relevant headers/CSP. Keep ordinary API and assets same-origin. Default loopback; LAN exposure is opt-in for the fake device and contains no actual credentials.
- All mutable state is in the Node process. No files, database, localStorage or service worker used as persistence. Reloading the browser retains server state; stopping/restarting the server resets it for all clients.

## Four simulated batteries

The user explicitly confirmed: **start with no saved batteries on every server restart; all four are available through scan/add.** A registration is not a continuously connected BLE link. Simulate connect/read/disconnect operations and retain their samples in memory while the process runs.

| Suggested synthetic name | SOC | Activity | Current example |
| --- | --- | --- | --- |
| Demo Full | 100% | Idle | 0 A |
| Demo Half | 50% | Idle | 0 A |
| Demo Load | 80% | Discharging | -4 A |
| Demo Charge | 30% | Charging | +5 A |

Use clearly synthetic, stable address/type IDs, advertised names and app suffixes, with deterministic plausible pack/cell voltages, temperatures and detail fields. Use the firmware's actual field names and units. Keep SOC/current constant for predictable design comparisons; a successful refresh renews timestamps and clears errors rather than drifting values. The charging fixture illustrates intended UI behavior; positive charging is still awaiting a real hardware capture.

Before scanning the registry is empty. Scan completes with four candidates. Register only after its simulated read completes; added batteries have valid samples. A later scan flags registered candidates appropriately. Removal permits re-adding. Renames/app suffixes survive browser reload but not server restart. Never use the ignored real inventory as fixture data.

## API compatibility and behavior

Use `main/web_server.cpp`, `main/monitor_service.cpp`, and `main/monitor_core.*` as the current contract. `tests/web_smoke.mjs` already has useful fixture shapes, but its immediate-done jobs and limited scan fixture are not sufficient as the interactive simulator's behavior. Avoid a mandatory refactor of the existing browser test just to share code; preserve the one-file server and existing coverage where practical.

| Route | Behavior |
| --- | --- |
| `GET /api/state` | Cached fleet, operation history, discoveries, generation, capacity, freshness, uptime and device status |
| `GET /api/batteries/<id>` | Cached full detail, or the device's not-found error |
| `POST /api/scan` | Return a job, then update discovery/generation on completion |
| `POST /api/register` | Validate generation/address/type/name/suffix, queue verification, then add |
| `POST /api/refresh` | Return job IDs for the fleet; honor `only_stale` and share pending work |
| `POST /api/batteries/<id>/refresh` | Queue/share a battery refresh |
| `POST /api/batteries/<id>/rename` | Apply valid alias/suffix in memory |
| `POST /api/batteries/<id>/remove` | Remove consistently with the device's pending-operation rules |

Mirror response fields, HTTP statuses, JSON errors, `X-Batdog-Request: 1`, content type, 512-byte accepted-body limit and relevant label/address validation. Malformed requests must return a bounded error rather than crash the server. Do not add a different mock-only API that requires branches in production JavaScript.

Simulate short asynchronous delays (for example a 0.5-second scan and 0.7-second read), bounded queued/running/done/error history, one active operation, and duplicate-operation sharing. Report pending/busy and measured job durations consistently. Separate discovery/scan generation from job IDs according to the firmware contract. Derive age from monotonic process time; preserve null/unknown vs zero semantics, current/activity sign/deadband, and the existing freshness/stale policy until that policy is deliberately changed in the periodic phase. HTTP state/details return immediately while jobs run.

Implemented opt-in scenario: `--fail-refresh` makes Demo Load registration succeed but every subsequent refresh fail with `response_timeout_or_disconnect`, retaining the previous sample with an explicit error/stale indicator. Normal startup preserves all four requested successful samples. There is no real connection retry/radio simulator, waveform generation or hardware RAM measurement; `heap_free` is a synthetic placeholder. Do not build a general battery simulator framework.

## Interactive UI work

Start by showing the current page against the simulator and ask which aspects the user wants to change. Make small reviewable iterations; do not preselect a wholesale redesign. All production UI edits stay in `main/web/` and work without environment detection or development-only assets. Keep untrusted battery names as text, retained sample age/errors visible, touch targets usable and layouts free of horizontal overflow. Preserve overview, scan/add, refresh all/per battery, details, rename and remove.

Retain the dependency-free embedded delivery and the ESP32's asset/heap budget. If the UI needs API/schema changes, call them out and implement the matching firmware contract with appropriate native checks before claiming deployability. The dev server must follow the device rather than silently extending only the mock API. Do not require a simulator feature in firmware just to aid previews.

## Acceptance and documentation

1. Launch from the documented command, load the actual page and see an empty saved list. Scan/add all four and verify the requested SOC/activity states and full details.
2. Verify visible asynchronous progress, duplicate clicks, Refresh all/per battery, rename/suffix, removal/re-add, unknown IDs and malformed requests. A second browser tab sees the same in-memory state.
3. Editing a web asset and reloading shows it without restarting Node. Browser reload retains registrations; Node restart clears registrations, names, samples, discoveries and jobs.
4. Check desktop and narrow/mobile layouts; optionally preview from iPhone with explicit LAN binding. Keep the existing `node tests/web_smoke.mjs` empty/five/ten scenarios passing after UI edits. Synthetic fixtures do not verify BLE or hardware.
5. Update README with actual Node prerequisites, start/stop/port/host commands, fixture behavior and persistence distinction. Record API assumptions/decisions in NOTES and the latest checkpoint in RESUME. Run appropriate focused server/contract checks without adding npm dependencies. Do not claim an unrun browser or hardware check passed.
6. After user acceptance, hand back the final UI changes for a real T8 build/flash/check. Any later OTA or hardware work needs its own phase.

## Suggested message to the UI agent

> Read AGENTS.md, docs/UI_DEV.md, docs/PLAN.md and docs/RESUME.md. Use the existing dependency-free tools/dev_server.mjs simulator; do not reimplement it. Work interactively with me on the UI/UX in main/web/, starting by showing the current page against the simulator and asking what I want to refine. The server starts with an empty registry and four discoverable demos; scan/add them for preview. Keep firmware API compatibility, run appropriate simulator/browser checks, and do not flash hardware or start OTA, periodic monitoring, MQTT or another board. Preserve my Git work and update the handoff notes with the result.
