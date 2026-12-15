# Batdog firmware plan

> Historical design and delivery plan through December 2026. See the [roadmap](../ROADMAP.md) for current priorities and the [changelog](../CHANGELOG.md) for firmware milestones and verification.

**Follow-up, 2026-12-11:** Prepared 0.6.2 adds browser-computed signed watts and green/red charging/discharging current to battery details, with neutral idle/stale/offline values. Build/native and browser checks pass; authenticated OTA upload remains the deployment step. No storage/API/history or locale changes. Current deployed acceptance below remains 0.6.1.

**UI revision, 2026-12-11:** The user reports 0.6.0 generally works and continues testing; they will investigate router mDNS/NTP configuration. Prepared 0.6.1 removes the offline word, adds discharge-session question-mark help, and replaces card voltage with the shared charge/discharge estimate after current. B1 is now the selected favicon; A2 remains an alternative. The 6771-byte multi-size icon is embedded and tested. Native/host/simulator/browser checks and the build pass. The user subsequently confirmed the OTA update works and reports mDNS/NTP working after router configuration changes. This is user-reported acceptance; the historical measured checkpoint below is 0.6.0. COM remains disconnected. Date formatting follows the browser runtime default; locale preference is the current discussion, with no code change yet.

**Current, 2026-12-10:** firmware 0.6.0 analytics/NTP/mDNS is built and deployed on the T8 for user review. Eight native suites, 65 Python tests, simulator/browser checks and bounded real settings/NTP/analytics/TLS/BLE/HTTP tests pass; see phase 7 and ANALYTICS.md. The saved ten-minute interval, four registrations and credentials are retained. Same-LAN `.local` resolution remains a user check because the test runner's routed path cannot exercise multicast discovery. The earlier approximately 24-hour user acceptance applies to 0.5.0 periodic monitoring; no equivalent analytics-duration run is claimed. MQTT/Home Assistant and hardware selection remain deferred. Protocol verification, sustained reliability and older OTA failure/rollback gaps remain explicit. See RESUME.md.

**Revised roadmap, 2026-11-15:** continue on the existing TTGO T8. Next: a dependency-free Node.js device simulator and interactive UI/UX refinement; then authenticated OTA; then configurable periodic monitoring. MQTT/Home Assistant integration is a separate decision after discussing its usefulness. Hardware selection and ports move to the end. Stamp Pico is no longer the mandatory next target; the user now owns an M5Stamp C3 and is also considering a LILYGO T-Display.

Status: the T8 functional checkpoint is validated on firmware 0.3.2. Two real batteries pass scan/register/read/Refresh all/details/rename/remove/re-add, registry persistence through software restart and power loss, and standalone operation in iPhone Safari. Automatic connection retry recovery, Wi-Fi provisioning/recovery, and the full HTTP checker pass. All 53 Python host tests, three native C++ suites, and the user-run empty/five/ten-battery browser fixture suite pass, with desktop/mobile screenshots reviewed. The larger browser tests use synthetic fixtures; physical ten-pack radio behavior is not claimed. Real final-failure/stale rendering across BLE/HTTP, sustained reliability, and provisional protocol fields remain broader verification gaps. See RESUME.md for evidence and [UI_DEV.md](UI_DEV.md) for the next agent's self-contained brief.

## Requested outcome

2026-10-20 update: all four known batteries were rediscovered; the preferred pair, including the nominal 50 Ah model, each passed three reads on 0.2.1. The later user-led WSLC investigation established a restricted loopback SSH builder, verified by the main agent with a real 0.3.0 build on 2026-10-22. Direct agent wslc access remains denied; autonomous builds use SSH without changing sandbox settings.

Phases 1-3 have reached the validated T8 checkpoint above. Do not repeat setup/protocol/web implementation or start hardware rollout. Outstanding protocol-field checks remain explicit and can continue during later T8 verification.

Monitor Redodo Bluetooth batteries described by the user as 12.8 V, 100 Ah, RG24. Serve a small local HTTP interface that lists registered batteries and their state of charge, discovers and adds batteries, refreshes readings, and shows all supported attributes for an individual battery. Design the monitoring layer to support periodic polling and MQTT publishing later.

Current hardware: TTGO T8 v1.8, last confirmed COM4 (enumerate ports before device actions). Later candidates: owned M5Stamp C3, a LILYGO T-Display with button-triggered battery summaries, and optionally the owned Stamp Pico. Exact T-Display variant and final target order are undecided.

Confirmed scale and clients: support at least five registered batteries, with a design and validation target of ten. The web interface must work on iPhone Safari and regular laptop browsers with responsive layouts and touch-friendly controls. The user currently reads the batteries with the Redodo iPhone app. The app’s serial label does not establish a BLE name or address.

## Confirmed decisions

- C++ application using ESP-IDF, with verified pinned container builds and isolated native Windows USB tools. No Docker Desktop. WSL/wslc works in the user's normal terminal; the agent builds through the restricted loopback SSH builder because direct wslc remains denied. See WSLC.md for lifecycle/authorization and README for current commands.
- Trusted-LAN HTTP monitoring without a login.
- USB serial Wi-Fi provisioning is preferred. No setup hotspot in the initial scope. A local credentials file is acceptable to the user as an alternative, but serial provisioning is the recommendation.
- Core monitoring now works. Refine the UI first, then add authenticated OTA on the T8 before periodic monitoring. Updates use USB until an OTA-capable baseline is installed and validated.
- Defer all new hardware work to the end. The user owns M5Stamp C3 and Stamp Pico, with a USB-to-TTL programmer for Pico. Supporting several boards remains possible; Pico is optional.
- Use a one-file, dependency-free Node.js development server serving the actual firmware web assets. Four synthetic batteries are discoverable; start with an empty registry on every server restart (confirmed by the user). No persistence.
- At least five registered batteries, design target ten, with iPhone and laptop browser support.
- The overview must show battery activity: Charging, Discharging, or Idle, derived from valid signed current. Unknown/unavailable and stale readings must be explicit. Keep activity separate from whether BLE is connected or a charge/discharge switch is enabled.

## Design at a glance

| Area | Baseline |
| --- | --- |
| Runtime | ESP32 C++ application using ESP-IDF; standalone 5 V power |
| Browser UI | One embedded responsive page, plain HTML/CSS/JavaScript |
| Overview | SOC percentage, required Charging/Discharging/Idle indicator, current, sample age, and read result; explicit Unknown when unavailable |
| Refresh | Show cached data immediately; enqueue stale readings on load; Refresh all and individual Refresh |
| Battery connections | One BLE operation at a time, normally connect/query/disconnect |
| Adding a battery | Explicit scan, user selection, protocol validation, friendly name, persistent registration |
| Details | Every supported, understood telemetry field with units; unsupported values shown as unavailable |
| Wi-Fi | One-time USB serial setup; credentials in NVS; automatic reconnect after reboot |
| HTTP access | Trusted LAN, no login for monitoring; no Wi-Fi credential endpoint |
| Build/debug | Pinned ESP-IDF container via wslc; native Windows flash/serial tools |
| Next work | Node.js device simulator and UI refinement, authenticated OTA, periodic monitoring, optional integration, then hardware |

The table summarizes the recommended implementation of the confirmed requirements. Read latency, protocol details, and precise memory limits require hardware measurements rather than further up-front user decisions.

## Proposed technology

- Implemented C++/ESP-IDF v5.5.6, ESP-NimBLE BLE host, built-in HTTP server, and NVS configuration storage.
- Build in the official ESP-IDF container image pinned to a supported release and image digest; flash and communicate with COM4 through a small isolated Windows Python environment with pinned esptool/serial dependencies. Full native ESP-IDF installation and Docker Desktop are unnecessary for this workflow.
- Runtime: built-in WSL container CLI `wslc.exe`, version 3.0.3.0 at setup. The persistent container, pinned toolchain, workspace mounting and Windows-visible build artifacts are verified. Both agent and user should prefer the restricted SSH build helper. Keep runtime-specific commands in host wrappers rather than firmware source.
- Fallback: Docker Engine inside a named WSL 2 Linux distribution. Invoke it from Windows through `wsl.exe -d <distro> -- docker ...`; the Windows agent does not need a Windows Docker daemon or an exposed TCP Docker API. Verify actual command access after reboot. The Windows workspace can be reached through the WSL mount path, and build artifacts must remain available to host flash tools. Do not move the project to a different filesystem without a demonstrated need; address performance if measured builds justify it.
- Alternative: install the pinned ESP-IDF SDK/tools in a dedicated directory with its own Python environment and activate its PATH only in the development shell. Avoid changes to global Python packages and system PATH. Save a reproducible installation configuration if this option is selected.
- Either workflow records dependency locks, target defaults, partition layout, exact SDK/tool versions, and scripted build/flash/monitor commands. Use generated flashing metadata rather than hard-coded offsets. Keep USB flashing, serial console, provisioning, and ping/pong checks on the Windows host; only one process owns COM4 at a time. A host serial helper must close the port before flashing. Container builds must not include Wi-Fi credentials.
- Target a 4 MB flash device without requiring external PSRAM. Verify actual T8 hardware in the first stage.
- Small embedded HTML/CSS/JavaScript page, without a frontend build framework or CDN. Serve JSON endpoints for data and actions. Embed assets in the application so OTA updates firmware and UI together.

C++/ESP-IDF was selected by the user. Earlier alternatives were MicroPython for interactive prototyping and PlatformIO/Arduino for initial setup convenience. Future tooling changes must preserve a reproducible build and direct host USB diagnostics.

## Proposed user experience

1. Open the overview and immediately see the latest in-memory readings, each with its age and last-attempt result. After a restart, values are unknown until read successfully; never display invented zero values.
2. Request a refresh automatically on page load, subject to a short freshness threshold, and offer Refresh all and per-battery Refresh. The page stays responsive while batteries are read. The threshold is to be selected after measuring real read latency.
3. Add battery starts a bounded BLE scan. Show advertised name, address and signal strength, identify likely supported devices, and let the user explicitly choose one. Validate its protocol with a telemetry read before reporting it as supported. Do not silently register nearby devices.
4. Save a friendly name and battery identity in configuration. Support renaming and removal. Configuration survives a reboot; frequently changing telemetry does not need flash persistence.
5. Open a battery detail view in the same page. Show supported pack, cell, temperature, capacity, cycle, health, and protection data with units and availability. The exact list depends on the protocol found on these batteries.
6. Distinguish registration, active BLE connection, last successful read, and last failed attempt. A registered battery remains visible when it is unreachable.

The recommendation is to connect, query, and disconnect one battery at a time, rather than maintain a BLE connection to every registered battery. Confirm this policy against observed battery behavior and desired latency.

Here, "registered" means saved in the monitor, while "connected" means an active BLE link during a read. The overview lists all registered batteries, including unreachable ones, and must not imply that cached readings are a live BLE connection. Refresh all shows progress and updates each row independently. SOC uses the BMS-reported value; do not estimate LiFePO4 SOC solely from pack voltage.

Derive Charging/Discharging/Idle from normalized signed current with a small zero-current deadband, independent of display rounding. Negative current is confirmed as discharge on a real battery; positive=charging matches the reference convention but awaits a positive hardware capture. Missing current produces Unknown, and stale retained activity must be labeled as the last observed state. A charge/discharge enable flag does not prove actual current flow.

Battery names in Batdog are editable aliases saved in its persistent registry; retain advertised identity separately. The tested advertisements and status messages have not exposed the user's custom Redodo names, so do not assume those names can be imported from telemetry. Optional user-supplied app serial suffixes can help cross-reference a battery. Keep the development inventory in ignored `.local/batteries.local.txt`, and use its friendly app name plus app-visible suffix whenever asking the user to check the phone app.

Five to ten registered batteries do not require five to ten simultaneous BLE connections. Fleet size primarily determines total refresh latency, per-battery deadlines, queue sizing, and snapshot storage. Show each battery's result as it arrives and fleet progress during Refresh all. Measure successful read duration and timeout behavior before setting a refresh-time expectation.

## Proposed architecture

```text
Browser -> HTTP API -> bounded operation queue -> battery worker
                          ^                        |
                          |                        v
                    future timer             BLE transport
                                                   |
                                             Redodo decoder
                                                   |
                                                   v
Browser <- HTTP API <- telemetry store <- validated sample
                            |
                            v
                     future MQTT publisher
```

- BLE transport owns discovery, connection, service discovery, notification subscription, request delivery, disconnects, deadlines, and cleanup.
- A protocol module owns framing, integrity validation, decoding, and normalization. It must tolerate notification fragmentation within bounded buffers and reject incomplete or invalid data. Confirm framing rules against captured responses before implementing them.
- One worker owns battery operations. HTTP handlers enqueue work and return immediately. Scans, reads, refreshes from multiple browser tabs, and future scheduled reads share the same coordination path.
- Deduplicate refreshes for a battery that already has an operation queued or running. Bound retries and queue capacity so one unreachable battery cannot stall the others indefinitely. HTTP clients can poll operation status briefly while a job is running.
- Keep normalized telemetry, per-field availability, sample time/age, last-attempt result, and operation state separate. Retain the previous valid sample after a failed read, with an explicit stale/error indication.
- Use monotonic time for timeouts and sample age. Add wall-clock timestamps when time synchronization is available; lack of internet must not prevent local monitoring.
- Keep configuration storage separate from transient samples. Store the BLE address type as well as the address; verify whether battery identity is stable across restarts before choosing its persistent key.
- Future periodic scheduling feeds the same queue. Future MQTT consumes validated samples independently of HTTP requests. Neither requires a browser to be open. MQTT outages must not block BLE reads or the UI.
- Keep GPIOs, LEDs, buttons, serial transport, and target settings in board-specific configuration. Avoid assumptions about two CPU cores or external PSRAM.

### Module and API boundaries

Organize the firmware into board configuration, Wi-Fi/configuration storage, BLE transport, Redodo framing/decoder, battery registry/worker, telemetry store, and HTTP/UI components. Keep the pure framing/decoder code independent of ESP-IDF so captured protocol fixtures can verify lengths, integrity, units, signs, and malformed data without needing a battery for every check. MQTT and scheduled polling are later modules; add the shared sample/queue interfaces now without implementing an unused MQTT service.

Suggested API contract: GET overview/detail endpoints return cached state only; POST scan/refresh endpoints return an operation identifier immediately; GET operation status reports queued/running/completed/error and per-battery results. Registration, rename, and removal use explicit mutating requests. Exact URL spelling is an implementation detail. Opening multiple browsers must not duplicate an already queued battery read. Poll operation progress only while needed; refreshing the browser does not create a continuous background battery polling service in v1.

Start with a configurable registry capacity of ten, bounded sample/frame buffers, bounded operation queue and timeouts, and no required PSRAM. Choose actual frame limits from verified protocol captures and enforce them before decoding. Check binary size against both reserved OTA slots and observe free heap during combined Wi-Fi/BLE/HTTP activity on the Pico-class memory budget. Do not promise a Refresh all duration until reads and unreachable-device behavior have been measured.

## Wi-Fi provisioning and local access

Use a USB serial setup flow for first connection and later credential changes. Proposed commands are `wifi setup`, `wifi status`, and `wifi forget`, alongside the initial `ping` command. Exact command spelling is an implementation detail; this is a small application console, not a dependency on the separate ESP-AT firmware. If an AT-style alias becomes desirable, it can invoke the same configuration service.

Provide a host helper that prompts for SSID and password, hides password input, and sends credentials over the local serial port. Firmware must not echo the password or include it in serial logs/status. Avoid credential-bearing command-line arguments, console history, and recorded serial transcripts. Bound input lengths and clear transient credential buffers when practical. Save credentials in NVS so reboots and ordinary USB/application updates retain them. NVS persistence alone is not protection against physical flash extraction; encrypted storage/secure boot can be considered separately if that threat becomes relevant.

Normal deployment is standalone: the ESP32 is supplied with 5 V and has no USB data connection or attached computer. On every boot it reads saved Wi-Fi credentials, reconnects, and starts the monitor automatically. USB configuration is a one-time setup or recovery operation, not a runtime dependency. Explicit credential removal, a full flash erase, or an incompatible storage change can remove the saved setup; ordinary power cycles must not.

Without credentials, remain available over serial with an explicit unconfigured message; do not create a fallback access point. On connection failure, report the reason, retry with bounded backoff, and preserve USB setup access. Failed Wi-Fi authentication must not permanently lock out configuration. `wifi status` may show SSID, connection state, and IP, but never the password. Expose no Wi-Fi credential read/write endpoint over HTTP in v1.

The overview and details are available over HTTP without a login on the trusted LAN. Normal scan/register/refresh operations are also proposed to use that same LAN trust boundary; firmware upload is absent from the initial version. Battery control/configuration commands are outside the monitoring scope; only allow known telemetry requests. A local build credentials file remains an optional fallback, not the normal workflow: it must be ignored by source control and would place secrets in firmware/build artifacts.

## Authenticated OTA implementation and acceptance

The compact UI is now accepted on the T8. Firmware 0.4.0 implements the OTA baseline; see [OTA.md](OTA.md) for setup/upload/recovery and RESUME.md for evidence. Real HTTPS upload and boot confirmation passed in the user terminal. Physical interrupted-update/rollback and concurrent TLS/BLE memory acceptance remain outstanding; the user explicitly authorized proceeding with periodic monitoring.

The design provides an authenticated firmware-upload flow with a user-set administrator password, no shared default credential, bounded uploads, target/image validation, and an inactive application slot. Reject unauthorized uploads before accepting firmware data. Reserve two application partitions and OTA metadata from the first firmware layout, although the upload UI and endpoint are deferred.

Enable ESP-IDF application rollback with a bounded local startup check. Battery availability or internet access must not be required to confirm a healthy firmware boot. Keep configuration compatible with rollback. Verify the complete build fits each application slot with useful headroom.

Password authentication over plain HTTP does not provide transport confidentiality. Select the OTA transport/authentication and password recovery details when that phase begins, before exposing an upload endpoint. The user's preference for secure credential setup should guide this choice. No OTA implementation is needed to finish the initial monitor. Do not put Wi-Fi or administrator passwords in documentation or source control.

Recommended starting point, pending the OTA phase's design check: authenticated HTTPS upload with a user-set administrator password, provisioned privately over USB. A local upload helper can validate a pinned device certificate without relying on a public CA; finalize browser certificate handling if browser upload is included. Keep ordinary trusted-LAN monitoring login-free. Measure TLS memory alongside Wi-Fi/BLE on the T8; stream into the inactive slot, limit concurrent uploads, and coordinate/pause BLE work as needed. Current free heap and slot headroom are encouraging measurements, not proof that a TLS configuration fits.

Install the OTA-capable application and rollback-enabled bootloader once over USB. Thereafter the same container build produces an application image containing both C++ and embedded web assets; upload that image over Wi-Fi, reboot, and verify version/health. Normal updates preserve the registry and Wi-Fi configuration. Do not upload the merged serial-flash image, bootloader, or partition table through this application-update path. COM is still useful for low-level diagnostics, first provisioning/new hardware, credential/network recovery, and recovery when firmware cannot serve OTA. Add bounded credential-free network diagnostics/version/update status so routine work can proceed without an attached serial monitor. Rollback detects specified startup failures; it does not guarantee detection of every UI or BLE regression.

OTA changes the device workflow, not agent permissions: this agent's current LAN sockets are blocked. Without an authorized network path, the user must run the documented local upload command just as they currently run live HTTP checks. Do not route arbitrary LAN traffic through the restricted builder.

## Delivery stages and acceptance criteria

### 1. Reproducible setup and COM4 ping/pong

Completed: ESP-IDF v5.5.6 project, UART smoke-test firmware, dual-slot 4 MB partition table, wslc build/image-lock script, isolated host setup/dependency-lock script, flash/serial helper, and manual commands in README.md. Ten host helper tests and Python/PowerShell syntax checks pass. The user successfully ran build.ps1 and setup-host.ps1; generated image and dependency locks plus build-environment.json were inspected. The agent probed ESP32-D0WD revision 1.0 / 4 MB flash on COM4, flashed at 460800 baud with all image hashes verified, and ran successful smoke checks before and after a user-confirmed physical unplug/reconnect. Each check includes twenty tokenized pings, malformed-input recovery, software reboot/boot banner, and COM port reopen. Initial free heap: 301,508 bytes; app image: 185,456 bytes. Details and fingerprint are in docs/NOTES.md.

WSL installation/reboot is complete. Agent checks: `wsl --version` and `wslc version` both report 3.0.3.0; `wsl --list --verbose` returns `Wsl/EnumerateDistros/Service/E_ACCESSDENIED`; `wslc image list` and `wslc run --rm hello-world` return `ERROR_FILE_NOT_FOUND`. WslService/vmcompute are running. The user successfully ran the container build in a normal terminal, and the agent consumed its Windows-visible artifacts for flashing. This validates the selected container workflow while preserving the distinction that autonomous container execution from the agent remains unavailable.

The direct-access failures above describe the original setup history, not an unresolved build blocker. The subsequent restricted SSH builder supports verified autonomous builds; use its probe/build commands. Do not change runtimes, reinstall WSL or weaken restrictions in response to direct-shell failures.

After design agreement and runtime validation, provision isolated host USB tools, recording exact versions. Read chip identity, flash capacity, and board markings as available. Build and flash minimal firmware, before adding Wi-Fi or BLE. Verify that generated firmware and flash metadata can be consumed by native Windows tools without a network serial bridge.

At 115200 baud, print a boot banner with firmware/build identity, chip/flash summary, reset reason, and an explicit ready message. Accept `ping` and return `pong`, ideally echoing a request token. Provide a small host check that sends multiple requests, validates replies, and records a short serial transcript. Reboot and repeat to verify recovery and host reconnect behavior.

Done when a clean build flashes to the T8 on COM4 and bidirectional serial debugging works reliably. Record actual results in README.md and docs/NOTES.md.

### 2. Verify one real battery's BLE protocol

Historical phase-2 checkpoint (superseded by the 0.3.2 checkpoint above): NimBLE with one connection, an asynchronous worker, eight-second scan with bounded/prioritized discovery cache, explicit indexed queries, GATT discovery, FFE1 notification subscription, and the single known FFE2 status request. Structured serial captures preserve raw notifications, accepted frames, provisional decoded samples, durations, and results. The SDK-independent decoder has native tests. Firmware 0.2.1 established battery-initiated MTU negotiation at 131 bytes, requiring peripheral/GATT-server support compiled in although the application is central/nonadvertising. Three batteries returned valid decoded samples; a fourth was subsequently verified. Ten of thirteen initial attempts succeeded in 1.5-2.2 seconds; three connection failures recovered cleanly. The app comparison and known-discharge captures confirmed SOC/rounded voltage and negative current meaning discharge. Positive charging, numeric current agreement and provisional fields remain outstanding. Phase 3 added bounded retry recovery and shared queue/store integration. The inventory lives in Git-ignored `.local/batteries.local.txt`.

The official phone app is Redodo on iPhone; it does not expose a technical Bluetooth name to the user. Discover advertised names using the stage-2 ESP32 scanner rather than requiring the user to find them beforehand. Log name (or unnamed), BLE address/type, RSSI, and advertised service UUIDs. The reported serial prefix may help identify the model but must not be assumed to equal the advertised name or encode its BLE address. Establish which physical battery each device represents before registering it.

Disconnect/close the Redodo app before the ESP32 test; temporarily disable phone Bluetooth through Settings if the phone keeps reconnecting. Use the app or manufacturer instructions to wake Bluetooth if needed. Start close to one battery, run a bounded scan, select its identity, discover GATT services, subscribe, and issue only the verified telemetry request. Do not require Windows Bluetooth pairing unless the actual GATT security behavior requires it.

Compare readings with the phone app in separate sessions, especially SOC, voltage, current sign, cell count, and temperatures. Capture representative complete responses and notification boundaries for decoder verification. Repeat across both nearby batteries to identify revisions or differences. Check upstream licenses before reusing implementation code.

Done when reads are repeatable, decoded values agree within sampling differences, invalid/truncated data is rejected, and timeouts/disconnects leave the worker usable.

### 3. Persistent registration, Wi-Fi, and web UI

Validated functional checkpoint reached on 0.3.2; the following criteria describe this stage's scope. Broader reliability/protocol gaps are listed above and in RESUME, rather than claimed complete.

Implement USB serial Wi-Fi provisioning, persistent battery registry, responsive overview/detail views, scan/add/rename/remove, operation queue, and manual refresh. Add refresh on page load after measuring latency. Log the LAN address and optionally advertise a local hostname with mDNS. Verify credential persistence, failed-authentication recovery, and absence of password echo/logging. The trusted-LAN monitoring page needs no login; no OTA endpoint is present.

Done when both nearby batteries can be registered and read, the browser remains responsive during a timeout, failed reads keep clearly dated previous data, concurrent browser refreshes do not duplicate BLE work, and configuration survives a power cycle.

Explicitly test deployment on a standalone 5 V power supply with no computer/USB data connection: Wi-Fi reconnects and the monitor is reachable from iPhone/laptop using the stored configuration.

Validate overview/detail/add/refresh flows on iPhone Safari and a laptop browser. Exercise registry, queue, and UI behavior with five and ten battery fixtures, including mixed success and timeout results. Keep fixture-based scale verification distinct from physical BLE validation; only the nearby real batteries can establish radio behavior and actual polling times until more hardware is available.

### 4. Node.js device simulator and interactive UI/UX refinement

The user split this stage into two tasks: implement and verify the simulator now using an explicitly requested implementation agent; leave interactive UI/UX refinement for a separate user-led agent later. [UI_DEV.md](UI_DEV.md) is the starting context for that later session. Do not redesign the page as part of building the server.

Simulator implementation is complete: `node tools/dev_server.mjs` serves the unchanged production assets at `http://127.0.0.1:8080`. The focused `node tests/dev_server_test.mjs` checks and independent existing HTTP checker pass against the simulator. See RESUME/NOTES for evidence. Interactive browser/iPhone preview and UI refinement remain pending with the user/later agent; this does not complete the entire UI phase or authorize moving to OTA.

Prefer one file, `tools/dev_server.mjs`, Node built-ins only, with no npm install/framework/build step. Serve the actual `main/web/` files directly on each request so editing them and reloading previews exactly the assets later embedded in firmware.

Expose four discoverable synthetic batteries: Idle 100%, Idle 50%, Discharging 80%, Charging 30%. Start with zero registered batteries after every process restart; scan/add them through the real page. All registration, names, samples and job state live only in process memory, shared across tabs. Browser reload retains the process's registry; restarting the process clears it. Mirror current API bodies/statuses, asynchronous job states, scan generation, deduplication, and sample age sufficiently to exercise the actual UI. Use synthetic identities only.

Default to loopback, configurable port; explicit LAN binding may support iPhone previews. No device proxy, COM, BLE, credentials, container, or firmware flash is needed. Keep layout/design decisions interactive with the user rather than preselecting a redesign here. Preserve the embedded asset path, existing API behavior and small-device budget. Optional failure/stale scenarios should remain simple and separate from the four default samples.

Done when scan/add, overview, all four activity/SOC combinations, full details, refresh/progress, rename/remove, browser reload and restart reset work against the same assets; laptop and iPhone layouts are checked. Retain the existing empty/five/ten fixture coverage. Document actual startup/stop/host/port commands in README when implemented. After UI acceptance, build and verify on the T8 once; simulator results are not hardware acceptance.

### 5. Authenticated OTA after core monitoring

Implement the agreed authentication and transport policy, firmware upload, image validation, and boot confirmation. Pause conflicting BLE operations during an upload if measurements justify it.

Done when an authorized update works, unauthorized/invalid/wrong-target uploads fail, configuration survives, and an interrupted upload preserves the running app. Verify rollback using a controlled failed-boot test with USB recovery available.

Validate first on the T8, without a Pico prerequisite. Include bounded remote diagnostics, version/boot confirmation, wrong-password attempts, truncated/oversized/wrong-target images, interrupted transfer, failed-startup rollback and preservation of names/Wi-Fi. Retain USB recovery while testing. Add manual build/upload, credential management, certificate trust and recovery instructions. Repeat on other boards only when they are selected in the final hardware phase.

### 6. Periodic monitoring on the T8

Status, 2026-12-10: The user reports that the 0.5.0 monitor worked for approximately 24 hours with no issues noticed. Periodic monitoring is accepted for normal use. This is user-reported operational evidence without a new uptime/heap trace; OTA interruption/rollback, longer measured mixed-result stability and protocol-field verification remain tracked separately. The integration decision has since been made: postpone MQTT/HA and discuss on-device analytics. No specific failure-injection result or physical five/ten-pack acceptance is inferred from the duration report.

Confirmed goals: poll without an open browser, roughly every 5-10 minutes, with a page-configurable interval; show when checks occurred; tolerate some batteries being unavailable. User-approved defaults: enabled at 5 minutes, a global interval adjustable from 1 to 60 minutes, plus Off. Firmware 0.5.0 implements these settings through the existing worker. Persist only configuration in NVS, never every telemetry sample. See README.md for controls and RESUME.md for validation evidence.

Feed the existing single BLE queue; do not create a second worker. Schedule each registered battery when due, spread work sequentially, and let successful manual reads satisfy that battery's next due time. Deduplicate timer/browser requests. Bound connection retries/backoff, yield after failures, continue other batteries, and retry an unavailable one at its next due time. Prevent overlapping cycles and catch-up bursts when a scan, slow operation or OTA makes a deadline pass. After reboot read configured batteries once through the queue, then resume the interval; no history backfill.

Show per battery: last attempt and its outcome, last successful sample age, pending work and next check. Distinguish a gateway that is reachable from a battery whose last read failed. Retain the last good data with error/age, never fabricate a zero or silently remove an unreachable registration. A fleet summary may report completed/total and successes/failures, without implying all samples were taken simultaneously.

Replace the current fixed 60-second stale policy with one appropriate to the configured interval and bounded read grace. Page-load freshness is separate: scheduled mode displays the cache and leaves due checks to the timer, so opening tabs does not create extra reads. Preserve current freshness/manual behavior when periodic mode is Off. A failed attempt must be visible immediately even if the previous sample is still within its expected age. Label old Charging/Discharging as last observed. Display relative ages using monotonic time; absolute timestamps require synchronized time and must explicitly remain unavailable until synchronized. Lack of internet must not stop monitoring.

Done when interval/Off survives restart, reads continue without browsers, timer/manual requests share jobs, one unreachable battery cannot prevent others updating, overdue work cannot grow without bound, UI freshness matches the interval, and repeated mixed-result cycles have stable queue/memory behavior on hardware. Test five/ten policies synthetically and real radio behavior separately.

### 7. Accumulated on-device analytics and local naming (approved implementation)

User approval, 2026-12-10: implement RAM-only analytics on the T8. Battery detail gets a rolling 24-hour SOC chart at ten-minute resolution, lowest SOC since restart/registration (first equal occurrence), discharge-session hours including idle/reset by charging, and time to reported 0%/100% using remaining Ah and up to three recent same-direction current readings. Start estimates with one reading; idle/direction changes/prolonged gaps reset smoothing. Three failed checks pause duration at the last successful reading; exclude unknown gaps on recovery. Use a nominal capacity fallback until the BMS full-capacity field is verified, with per-battery overrides for different pack capacities. No sample history persistence, MQTT or board port.

Optional asynchronous NTP defaults to the router, configurable over COM; dates use synchronized time, relative ages work without it, and durations use monotonic time. mDNS uses saved default hostname `batdog` and COM override. The browser draws the chart near the top of details; cards remain compact and history is omitted from the overview response. Full semantics, commands and verification are in [ANALYTICS.md](ANALYTICS.md). Version 0.6.0 is deployed; native/host/simulator/browser and bounded real tests pass. Next: user UI review and a same-LAN `.local` check, followed by longer analytics observation. NTP succeeded with a temporary public override, then the router default was restored; the router did not synchronize during the bounded test.

### Deferred: MQTT / Home Assistant integration

Decision, 2026-12-10: the user explicitly postpones MQTT/HA because they have no active installation. It is not the next implementation task or a dependency for on-device analytics. Retain the considerations below for a future user-requested revisit; no broker/integration work is currently authorized.

Recommendation: deliver periodic monitoring independently, keep MQTT deferred until there is a concrete broker/consumer requirement. MQTT is not needed to display status or to integrate initially with a Home Assistant instance on the same LAN. HA can poll the existing cached JSON endpoint with its RESTful integration; identify batteries by stable ID rather than array order and expose sample age/error. HA's HTTP polling must not start a BLE query per request. This route needs some HA configuration but no MQTT broker or custom firmware protocol.

MQTT becomes useful for push updates, multiple consumers, HA device/entity discovery and availability, and automations/alerts driven by new samples. It adds a broker and credential/reconnection/discovery management even on the same LAN. MQTT alone supplies neither a remote-access dashboard nor long-term history; a consumer stores/history/alerts, and off-LAN access still needs an appropriate network/service path. The existing page is local unless reached through such a path.

If selected: disabled by default; publish normalized samples after successful reads and battery health/failure/age separately. Use stable gateway/battery identifiers, QoS/retention chosen for the consumer, bounded reconnect/buffers, and separate gateway Last Will availability from battery freshness. A retained old sample must never look like a new successful read. Add optional HA discovery only when its entity/topic/lifecycle contract is chosen; remove discovery records on battery removal and reannounce after broker/HA restart. Store credentials privately and never expose them in status/logs. Broker outages must not stall BLE/HTTP; test that independence before acceptance. Final topic schema, broker setup, transport and entity selection remain open.

### 8. Hardware selection and optional ports (last)

Revisit after the T8 UI, OTA and periodic work. Candidates: owned M5Stamp C3; LILYGO T-Display (exact model/chip/display/buttons to be selected) for quick battery statistics on button press; optional Stamp Pico. Multiple targets may be implemented, but none is mandatory yet and Pico is not the primary path.

Each selected target needs its own SDK target/build defaults, serial/boot/pin configuration, memory and OTA-size checks, and physical Wi-Fi/BLE/HTTP/update verification. Do not claim support from compilation alone. Display/button code consumes the shared cached store and uses the common queue for a requested refresh; screen rendering must not block or own BLE. Decide the screen/wake/button behavior with the user once the specific board is selected. Finish per-board installation and recovery docs at that time.

## Debugging and documentation

Use consistent serial logs with timestamp/uptime, severity, subsystem, battery alias, and operation identifier. Log state transitions, scan/connect/read durations, specific failures, retry decisions, Wi-Fi status, firmware identity, and reset reason. Keep routine output compact and raw BLE frames behind an explicit debug level. Never log passwords or future MQTT credentials.

README.md is for actual user setup and operation. docs/NOTES.md records verified protocol behavior, architectural decisions and their reasons, hardware observations, and test evidence. This plan becomes the agreed reference after discussion; proposals must not be recorded as confirmed decisions prematurely.

## Remaining validation and later decisions

- Agent builds through the restricted SSH builder are verified; direct wslc runtime access remains denied. Container lifecycle operations still require the user's normal terminal. Preserve ignored builder state and coordinate a single build at a time.
- All four known batteries returned telemetry without a pairing/PIN exchange; other revisions remain unverified. Scale is settled at at least five batteries, with ten as the current design target; the phone app is Redodo on iPhone.
- Hardware selection is postponed; M5Stamp C3 is now physically owned, Pico is optional, and the T-Display variant/display interaction is undecided.
- Standalone 5 V power without USB data is confirmed. Do not add deep sleep or require a host computer/internet for local monitoring.
- OTA uses a separate HTTPS service, USB-enrolled certificate pin, privately provisioned password-derived bearer credential, inactive-slot upload and startup rollback. Real HTTPS upload and boot confirmation passed; physical interruption/failed-startup rollback and concurrent TLS/BLE memory acceptance remain pending. See OTA.md.

## Research references

See docs/NOTES.md for official hardware/tooling references, protocol implementations, and the four-battery hardware evidence. Provisional field interpretation and later hardware targets remain under validation.

Checked for this revision: [ESP-IDF v5.5.6 OTA and rollback](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32/api-reference/system/ota.html), [Home Assistant RESTful integration](https://www.home-assistant.io/integrations/rest/), and [Home Assistant MQTT / discovery](https://www.home-assistant.io/integrations/mqtt/). These support the update and integration options; the phase order and recommended defaults above are project decisions/proposals.
