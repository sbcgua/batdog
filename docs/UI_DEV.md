# UI development server and interactive refinement handoff

Status: planned on 2026-11-15; no server has been implemented by this planning revision. The user will use a separate agent interactively. This brief is the next work item in [PLAN.md](PLAN.md), phase 4.

## Goal and scope

Let the user edit and try the actual ESP32 monitor pages without repeatedly compiling/flashing. Build a small simulated device API and serve the exact same HTML/CSS/JavaScript as firmware. Then refine the UI with the user, keeping laptop browsers and iPhone Safari in scope.

Work on the T8's existing web interface. Do not implement OTA, periodic monitoring, MQTT, a display, or another hardware target in this task. No device connection, battery access, real credentials or container build is needed to start. Do not flash hardware while experimenting; the final accepted UI gets a separate T8 build/check.

## Deliverable and startup

- Prefer a single `tools/dev_server.mjs`, using only Node.js built-ins. Node 24 is already the baseline for the existing optional browser harness. No npm packages, framework, asset bundler or install step.
- Planned invocation: `node tools/dev_server.mjs`. Default `http://127.0.0.1:8080`; permit `--port` and an explicit `--host` for LAN/iPhone preview. Handle an occupied port with a clear message. Print the actual address and Ctrl+C stop instruction. These commands become runnable only after implementation.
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

Optional, after the core server works: a small documented flag/scenario for a failed read and stale retained sample so the user can refine those states. It must be opt-in and must not change the requested four normal fixtures. Do not build a general battery simulator framework.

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

> Read AGENTS.md, docs/UI_DEV.md, docs/PLAN.md and docs/RESUME.md. Implement the one-file dependency-free Node.js device simulator described in docs/UI_DEV.md, serving the actual firmware web assets and starting with an empty registry and four discoverable synthetic batteries. Document and verify it. Then work interactively with me on the UI/UX; start by showing the current page against the simulator. Keep firmware API compatibility and do not flash hardware or start OTA, periodic monitoring, MQTT or another board. Preserve my Git work and update the handoff notes with the result.
