# Batdog firmware plan

**User planning constraint, 2026-11-14:** hold before the M5Stack Pico target phase. The user will supply a plan change. Continue T8 phase-3 validation, but do not start Pico wiring, target work, flashing, or rollout until the revised plan is provided.

Status, 2026-11-14: the T8 functional checkpoint is validated on firmware 0.3.2. Two real batteries pass scan/register/read/Refresh all/details/rename/remove/re-add, registry persistence through software restart and power loss, and standalone operation in iPhone Safari. Automatic connection retry recovery, Wi-Fi provisioning/recovery, and the full HTTP checker pass. All 53 Python host tests, three native C++ suites, and the user-run empty/five/ten-battery browser fixture suite pass, with desktop/mobile screenshots reviewed. The larger browser tests use synthetic fixtures; physical ten-pack radio behavior is not claimed. Real final-failure/stale rendering across BLE/HTTP, sustained reliability, and provisional protocol fields remain broader verification gaps. Hold before the Pico phase for the user's revised plan; do not advance to another target or OTA automatically. See RESUME.md for the handoff and evidence.

## Requested outcome

2026-10-20 update: all four known batteries were rediscovered; the preferred pair, including the nominal 50 Ah model, each passed three reads on 0.2.1. The later user-led WSLC investigation established a restricted loopback SSH builder, verified by the main agent with a real 0.3.0 build on 2026-10-22. Direct agent wslc access remains denied; autonomous builds use SSH without changing sandbox settings.

Resume checkpoint: the user agreed to the phase-3 sequence (persistent USB Wi-Fi setup, battery registry, web UI, and bounded connection recovery), then requested a break before implementation. Start with Wi-Fi credential persistence and reconnect after power loss. See [RESUME.md](RESUME.md) for the current handoff. Outstanding protocol-field checks remain explicit and can continue alongside phase 3; do not restart completed design/build/serial work.

Monitor Redodo Bluetooth batteries described by the user as 12.8 V, 100 Ah, RG24. Serve a small local HTTP interface that lists registered batteries and their state of charge, discovers and adds batteries, refreshes readings, and shows all supported attributes for an individual battery. Design the monitoring layer to support periodic polling and MQTT publishing later.

Initial hardware: TTGO T8 v1.8 on COM4. Subsequent hardware: M5Stack Stamp Pico v1.0, identified by the user during discussion. Future hardware: an M5Stack ESP32-C3 board, not yet owned.

Confirmed scale and clients: support at least five registered batteries, with a design and validation target of ten. The web interface must work on iPhone Safari and regular laptop browsers with responsive layouts and touch-friendly controls. The user currently reads the batteries with the Redodo iPhone app. One reported battery serial prefix is `BDR12100-BNN-B6Q...`; this is not a verified BLE name or address.

## Confirmed decisions

- C++ application using ESP-IDF, with container builds and isolated native Windows USB tools. No Docker Desktop. The user installed WSL/wslc and rebooted; both report 3.0.3.0. The user confirmed `wslc run --rm hello-world` succeeds in a normal terminal. Use `wslc` as the intended runtime, subject to ESP-IDF image/build verification and resolving agent command access.
- Trusted-LAN HTTP monitoring without a login.
- USB serial Wi-Fi provisioning is preferred. No setup hotspot in the initial scope. A local credentials file is acceptable to the user as an alternative, but serial provisioning is the recommendation.
- OTA is a separate phase after the main monitoring functionality works; updates use USB until then.
- Make the T8 work first, then roll out to Stamp Pico. The user has the required USB-to-TTL programmer for the Pico.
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
| Later work | Pico rollout after T8; authenticated OTA after core monitoring; periodic polling/MQTT and C3 later |

The table summarizes the recommended implementation of the confirmed requirements. Read latency, protocol details, and precise memory limits require hardware measurements rather than further up-front user decisions.

## Proposed technology

- Confirmed C++/ESP-IDF; proposed ESP-NimBLE BLE host, built-in HTTP server, and NVS configuration storage.
- Build in the official ESP-IDF container image pinned to a supported release and image digest; flash and communicate with COM4 through a small isolated Windows Python environment with pinned esptool/serial dependencies. Full native ESP-IDF installation and Docker Desktop are unnecessary for this workflow.
- Intended runtime: built-in WSL container CLI `wslc.exe`. Installed version is 3.0.3.0, verified after reboot. Still verify the pinned ESP-IDF image's entrypoint/toolchain, workspace mounting, generated artifacts visible to Windows, and a clean build once command access works. Keep runtime-specific commands in the host build wrapper rather than in firmware source.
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

Battery names in Batdog are editable aliases saved in its persistent registry; retain advertised identity separately. The tested advertisements and status messages have not exposed the user's custom Redodo names, so do not assume those names can be imported from telemetry. Optional user-supplied app serial suffixes can help cross-reference a battery. Keep the development inventory in ignored `docs/batteries.local.txt`, and use its friendly app name plus app-visible suffix whenever asking the user to check the phone app.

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

## Later OTA phase

After core monitoring works, provide an authenticated firmware-upload flow with a user-set administrator password, no shared default credential, bounded uploads, target/image validation, and an inactive application slot. Reject unauthorized uploads before accepting firmware data. Reserve two application partitions and OTA metadata from the first firmware layout, although the upload UI and endpoint are deferred.

Enable ESP-IDF application rollback with a bounded local startup check. Battery availability or internet access must not be required to confirm a healthy firmware boot. Keep configuration compatible with rollback. Verify the complete build fits each application slot with useful headroom.

Password authentication over plain HTTP does not provide transport confidentiality. Select the OTA transport/authentication and password recovery details when that phase begins, before exposing an upload endpoint. The user's preference for secure credential setup should guide this choice. No OTA implementation is needed to finish the initial monitor. Do not put Wi-Fi or administrator passwords in documentation or source control.

## Delivery stages and acceptance criteria

### 1. Reproducible setup and COM4 ping/pong

Completed: ESP-IDF v5.5.6 project, UART smoke-test firmware, dual-slot 4 MB partition table, wslc build/image-lock script, isolated host setup/dependency-lock script, flash/serial helper, and manual commands in README.md. Ten host helper tests and Python/PowerShell syntax checks pass. The user successfully ran build.ps1 and setup-host.ps1; generated image and dependency locks plus build-environment.json were inspected. The agent probed ESP32-D0WD revision 1.0 / 4 MB flash on COM4, flashed at 460800 baud with all image hashes verified, and ran successful smoke checks before and after a user-confirmed physical unplug/reconnect. Each check includes twenty tokenized pings, malformed-input recovery, software reboot/boot banner, and COM port reopen. Initial free heap: 301,508 bytes; app image: 185,456 bytes. Details and fingerprint are in docs/NOTES.md.

WSL installation/reboot is complete. Agent checks: `wsl --version` and `wslc version` both report 3.0.3.0; `wsl --list --verbose` returns `Wsl/EnumerateDistros/Service/E_ACCESSDENIED`; `wslc image list` and `wslc run --rm hello-world` return `ERROR_FILE_NOT_FOUND`. WslService/vmcompute are running. The user successfully ran the container build in a normal terminal, and the agent consumed its Windows-visible artifacts for flashing. This validates the selected container workflow while preserving the distinction that autonomous container execution from the agent remains unavailable.

Resolve agent command access before autonomous build validation, or explicitly use user-run build commands while the agent prepares/reviews artifacts. Do not change runtimes or reinstall WSL merely in response to the restricted-shell failures. Docker Engine inside WSL is a fallback for a demonstrated wslc build incompatibility, not an established fix for agent access. Do not disable restrictions or install Docker Desktop as an automatic workaround.

After design agreement and runtime validation, provision isolated host USB tools, recording exact versions. Read chip identity, flash capacity, and board markings as available. Build and flash minimal firmware, before adding Wi-Fi or BLE. Verify that generated firmware and flash metadata can be consumed by native Windows tools without a network serial bridge.

At 115200 baud, print a boot banner with firmware/build identity, chip/flash summary, reset reason, and an explicit ready message. Accept `ping` and return `pong`, ideally echoing a request token. Provide a small host check that sends multiple requests, validates replies, and records a short serial transcript. Reboot and repeat to verify recovery and host reconnect behavior.

Done when a clean build flashes to the T8 on COM4 and bidirectional serial debugging works reliably. Record actual results in README.md and docs/NOTES.md.

### 2. Verify one real battery's BLE protocol

Implementation in progress: NimBLE with one connection, an asynchronous worker, eight-second scan with bounded/prioritized discovery cache, explicit indexed queries, GATT discovery, FFE1 notification subscription, and the single known FFE2 status request. Requesting further work while busy returns an explicit error. Structured serial captures preserve raw notifications, accepted frames, provisional decoded samples, durations, and results. The decoder is SDK-independent and its C++ tests run in the container before compiling firmware. Seventeen host-side tests pass. Firmware 0.2.1 builds, is flashed, and passes serial checks. It answers battery-initiated MTU negotiation (131 bytes), which requires compiling peripheral/GATT-server support in this SDK; the application remains a central and does not advertise. Three batteries returned valid decoded samples. Ten of thirteen attempts succeeded in 1.5–2.2 seconds; three connection-establishment failures recovered cleanly. The user confirmed SOC and rounded voltage against Redodo; known-discharge captures confirmed negative current means discharge. Positive charging, numeric current agreement with the app, and other provisional fields remain under validation. Connection reliability needs further assessment; simply adding two seconds between requests did not eliminate the failures. The inventory lives in Git-ignored `docs/batteries.local.txt`.

The official phone app is Redodo on iPhone; it does not expose a technical Bluetooth name to the user. Discover advertised names using the stage-2 ESP32 scanner rather than requiring the user to find them beforehand. Log name (or unnamed), BLE address/type, RSSI, and advertised service UUIDs. The reported serial prefix may help identify the model but must not be assumed to equal the advertised name or encode its BLE address. Establish which physical battery each device represents before registering it.

Disconnect/close the Redodo app before the ESP32 test; temporarily disable phone Bluetooth through Settings if the phone keeps reconnecting. Use the app or manufacturer instructions to wake Bluetooth if needed. Start close to one battery, run a bounded scan, select its identity, discover GATT services, subscribe, and issue only the verified telemetry request. Do not require Windows Bluetooth pairing unless the actual GATT security behavior requires it.

Compare readings with the phone app in separate sessions, especially SOC, voltage, current sign, cell count, and temperatures. Capture representative complete responses and notification boundaries for decoder verification. Repeat across both nearby batteries to identify revisions or differences. Check upstream licenses before reusing implementation code.

Done when reads are repeatable, decoded values agree within sampling differences, invalid/truncated data is rejected, and timeouts/disconnects leave the worker usable.

### 3. Persistent registration, Wi-Fi, and web UI

Implement USB serial Wi-Fi provisioning, persistent battery registry, responsive overview/detail views, scan/add/rename/remove, operation queue, and manual refresh. Add refresh on page load after measuring latency. Log the LAN address and optionally advertise a local hostname with mDNS. Verify credential persistence, failed-authentication recovery, and absence of password echo/logging. The trusted-LAN monitoring page needs no login; no OTA endpoint is present.

Done when both nearby batteries can be registered and read, the browser remains responsive during a timeout, failed reads keep clearly dated previous data, concurrent browser refreshes do not duplicate BLE work, and configuration survives a power cycle.

Explicitly test deployment on a standalone 5 V power supply with no computer/USB data connection: Wi-Fi reconnects and the monitor is reachable from iPhone/laptop using the stored configuration.

Validate overview/detail/add/refresh flows on iPhone Safari and a laptop browser. Exercise registry, queue, and UI behavior with five and ten battery fixtures, including mixed success and timeout results. Keep fixture-based scale verification distinct from physical BLE validation; only the nearby real batteries can establish radio behavior and actual polling times until more hardware is available.

### 4. Validate the M5Stack Pico target and finish core monitoring docs

**On hold at the user's request.** The rollout text below is historical planning and must be revisited after the user supplies the change; completing T8 validation does not authorize starting this phase.

Only after core monitoring works on the T8, confirm the physical Stamp Pico and use the user's USB-to-TTL programmer for its first flash. Repeat serial, provisioning, Wi-Fi/BLE coexistence, and all web flows on that hardware. Record firmware/RAM sizes and a sustained monitoring/refresh run. Document installation, battery wake/connection steps, troubleshooting, log levels, and USB recovery. Complete these main functionality checks before beginning the OTA phase.

### 5. Authenticated OTA after core monitoring

Implement the agreed authentication and transport policy, firmware upload, image validation, and boot confirmation. Pause conflicting BLE operations during an upload if measurements justify it.

Done when an authorized update works, unauthorized/invalid/wrong-target uploads fail, configuration survives, and an interrupted upload preserves the running app. Verify rollback using a controlled failed-boot test with USB recovery available.

Repeat update/recovery checks on both T8 and Stamp Pico and add firmware-upload, password management, and rollback instructions to the user documentation.

### Later: periodic monitoring, MQTT, and C3

Add configurable periodic reads, MQTT configuration and publishing, freshness/availability reporting, and reconnect behavior. Select MQTT topics and payload details when the broker/consumer requirements are known. C3 gets its own build target, pin/serial settings, memory-budget checks, and physical verification; do not claim hardware support based only on compilation.

## Debugging and documentation

Use consistent serial logs with timestamp/uptime, severity, subsystem, battery alias, and operation identifier. Log state transitions, scan/connect/read durations, specific failures, retry decisions, Wi-Fi status, firmware identity, and reset reason. Keep routine output compact and raw BLE frames behind an explicit debug level. Never log passwords or future MQTT credentials.

README.md is for actual user setup and operation. docs/NOTES.md records verified protocol behavior, architectural decisions and their reasons, hardware observations, and test evidence. This plan becomes the agreed reference after discussion; proposals must not be recorded as confirmed decisions prematurely.

## Remaining validation and later decisions

- Agent builds through the restricted SSH builder are verified; direct wslc runtime access remains denied. Container lifecycle operations still require the user's normal terminal. Preserve ignored builder state and coordinate a single build at a time.
- All four known batteries returned telemetry without a pairing/PIN exchange; other revisions remain unverified. Scale is settled at at least five batteries, with ten as the current design target; the phone app is Redodo on iPhone.
- No additional up-front hardware question: the user has the Stamp Pico programmer. Verify the module and wiring before its rollout.
- Standalone 5 V power without USB data is confirmed. Do not add deep sleep or require a host computer/internet for local monitoring.
- OTA transport/authentication details are deliberately deferred to that later phase.

## Research references

See docs/NOTES.md for official hardware/tooling references, protocol implementations, and the four-battery hardware evidence. Provisional field interpretation and later hardware targets remain under validation.
