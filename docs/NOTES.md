# Durable research and architecture notes

> Historical research and verification log. See the [changelog](../CHANGELOG.md) for release milestones, the [setup guide](SETUP.md) for instructions, and the [roadmap](../ROADMAP.md) for current priorities.

## 2026-10-17: initial investigation

The workspace was empty and was not a Git repository. No applicable AGENTS.md was found in the workspace or inspected ancestor directories. No firmware, setup, serial exchange, or battery test has been performed.

Read-only host inspection found Python 3.14, Git, VS Code, and an enumerated COM4 port. Docker, PlatformIO, and idf.py were not found on PATH; this does not prove they are absent elsewhere. Enumeration confirms the port exists, not that flashing or serial exchange works. Use a Python version supported by the selected toolchain; do not assume the existing interpreter is compatible with every dependency.

## Hardware evidence

- [LILYGO T8 documentation](https://wiki.lilygo.cc/products/t8-series/t8/) describes an ESP32-WROVER board with 4 MB flash and PSRAM, including a v1.8 revision. Verify the actual attached module and memory before enabling board-specific features. Its example Huge APP partition layout excludes OTA and is unsuitable if we reserve dual application slots.
- [M5Stamp Pico documentation](https://docs.m5stack.com/en/core/Stamp-Pico) identifies ESP32-PICO-D4, 4 MB flash, and a required external USB-TTL downloader for initial flashing. This is the same original ESP32 processor family as WROVER, packaged differently. The user identified their board as M5Stack Stamp Pico v1.0 and supplied this documentation link, with some uncertainty about the link. The user subsequently confirmed that they have the USB-to-TTL programmer. Confirm physical module and wiring before flashing; get the T8 working first.
- [M5Stamp C3 documentation](https://docs.m5stack.com/en/core/Stamp-C3) identifies ESP32-C3, a single-core RISC-V processor and 4 MB flash. It needs a different build target from the original ESP32.
- [Espressif BLE overview](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/ble/overview.html) lists NimBLE support for both ESP32 and ESP32-C3 and notes its lower heap/flash requirements compared with Bluedroid. This supports a shared BLE implementation, subject to target-specific validation.

## Protocol evidence and unknowns

The user requires at least five batteries and does not currently expect more than ten. Clients are iPhone and laptop browsers. The installed phone app is Redodo on iPhone. The displayed serial is a label/model clue and does not establish the BLE protocol, name, or address. Discover advertisements with the stage-2 ESP32 scanner. Plan scale checks with five/ten fixtures and distinguish those from actual tests on the couple of batteries available nearby.

[Redodo's Group 24 product page](https://www.redodopower.com/products/12v-100ah-group-24-battery-with-bluetooth) confirms a Bluetooth 12.8 V/100 Ah product. Its current model identifier does not establish the protocol revision of the user's RG24 units.

The [aiobmsble Redodo implementation](https://raw.githubusercontent.com/patman15/aiobmsble/main/aiobmsble/bms/redodo_bms.py) is a primary implementation reference. It matches several Redodo names, uses service FFE0 with notify FFE1/write FFE2, and validates response length and checksum. It exposes pack and cell readings, capacity, health, cycles, temperatures, and flags. Treat these as a candidate protocol, not verified RG24 compatibility. It is Apache-2.0 licensed; preserve applicable notices if adapting code. Pin the exact upstream revision if it is used during implementation.

[bmsmon](https://github.com/mkeguy106/bmsmon) is another primary implementation reference for related batteries. Its README explicitly cautions that its legacy CLI can mishandle truncated or fragmented messages. Do not treat a plausible CLI reading as protocol proof. Compare complete real frames and current decoders before choosing offsets or framing assumptions.

Unknown until hardware tests: advertised name, address stability/type, GATT layout, security/PIN requirements, notification fragmentation, required wake procedure, connection ownership limits, read duration, exact supported fields, and validity of any model-specific flags.

## Tooling and OTA references

- [ESP-IDF Windows setup](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/get-started/windows-setup.html) documents EIM, version selection, and an installation configuration reusable on another machine. Proposed native setup should record a fixed release and sanitize any machine-specific paths.
- [Official IDF Docker image](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/tools/idf-docker-image.html) supports versioned build environments. Container workflow uses a pinned image/digest for compilation and isolated native host tools for COM4 flashing/monitoring, avoiding serial passthrough. The user rejects Docker Desktop and will install/update WSL and reboot before environment work.
- [Microsoft WSL containers](https://learn.microsoft.com/en-us/windows/wsl/wsl-container) and [container tutorial](https://learn.microsoft.com/en-us/windows/wsl/tutorials/wsl-containers), checked 2026-10-17, document built-in `wslc.exe`, requiring WSL 2.9.3 or later. Recommendation is to try it for the simple ESP-IDF batch build and verify image entrypoint, workspace mounts, and Windows-visible artifacts before declaring it the working runtime. Local command lookup found `wsl.exe`, but not `wslc`; no WSL/container command has been run to establish installed versions or readiness.
- [WSL command reference](https://learn.microsoft.com/en-us/windows/wsl/basic-commands) supports invoking Linux commands in a named distribution from Windows. Docker Engine inside WSL 2 is the fallback; a host wrapper can call `wsl.exe -d <distro> -- docker ...` without exposing the daemon over TCP. Agent command access remains to be validated after the user's reboot.
- [ESP-IDF NVS](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/storage/nvs_flash.html) provides flash-backed persistent configuration. Confirmed operating model is standalone ESP32 on 5 V power with no host or USB data connection. Saved Wi-Fi credentials and battery registry must survive resets/power cycles, and the monitor must start automatically. This requirement is distinct from any future timer-driven battery polling; the initial version still reads on user/page requests.
- [Downloadable IDF tools](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/tools/idf-tools.html) documents side-by-side tool versions, dedicated Python environments, and shell-scoped PATH activation. Native installation need not replace global Python packages or permanently modify system PATH.
- [esptool installation](https://docs.espressif.com/projects/esptool/en/latest/esp32/installation.html) documents isolated virtual environments and [firmware flashing](https://docs.espressif.com/projects/esptool/en/latest/esp32/esptool/flashing-firmware.html) explains consuming generated flash arguments. This supports building in Docker while flashing on Windows without installing the full native SDK.
- [ESP-IDF console](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/system/console.html) supports registering application commands. [ESP-AT commands](https://docs.espressif.com/projects/esp-at/en/latest/esp32/AT_Command_Set/Wi-Fi_AT_Commands.html) belong to the separate ESP-AT firmware; our application does not need ESP-AT to provide a USB Wi-Fi setup command. Prevent password entry from being echoed, stored in command history, or included in logs.
- [PlatformIO Espressif platform](https://docs.platformio.org/en/latest/platforms/espressif32.html) supports Arduino and ESP-IDF and recommends pinning platform versions. PlatformIO is a development/build system, distinct from choosing Arduino versus ESP-IDF as the framework.
- [MicroPython BLE](https://docs.micropython.org/en/latest/library/bluetooth.html) supports the central/client roles required for querying batteries and recommends aioble for higher-level applications. Choosing C++ would be an engineering preference for this project, not a claim that MicroPython cannot meet the functionality.
- [ESP-IDF HTTP server](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/protocols/esp_http_server.html) provides the embedded HTTP server. Proposed handlers should enqueue battery operations so long BLE waits do not occupy the HTTP server task.
- [ESP-IDF OTA](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/system/ota.html) describes application slots, boot confirmation, and rollback. Application rollback needs compatible persistent configuration; unavailable batteries must not fail firmware health checks. Authentication of a custom upload endpoint is application work.

## Decision status

Confirmed by the user: C++/ESP-IDF; Wi-Fi provisioning preferably over USB serial (local file also acceptable); standalone operation on 5 V without USB data; monitoring over HTTP on a trusted LAN with no login; OTA as a separate phase after main functionality; T8 first, Stamp Pico later with an available USB-to-TTL programmer. At least five batteries are required, and ten is the current scale target. User wants WSL-hosted containers without Docker Desktop and has completed WSL installation/reboot. Intended runtime is `wslc`, with Docker Engine inside WSL 2 only as a compatibility fallback. Keep native Windows USB tools isolated; no full native ESP-IDF install is required. See post-reboot evidence below for outstanding agent access.

## Resume checkpoint before WSL installation/reboot

The user initialized Git and committed the current artifacts. A subsequent `git status --short --branch` showed clean `master` before this checkpoint was added. This checkpoint itself is a documentation change; no commit was created by the agent.

No firmware code, SDK/container installation, flashing, serial exchange, or real BLE test has been performed. No background task or open serial session needs preserving. COM4 was enumerated earlier; recheck its identity after reboot.

Resume in this workspace by reading README.md, docs/PLAN.md, this file, and any newly applicable AGENTS.md. The task has been design/planning only so far; do not interpret this checkpoint as permission to implement the whole firmware. The user plans to install/update WSL and reboot. When they return ready to continue, validate WSL and `wslc` versions, ability to run the pinned official ESP-IDF image, workspace mounts, and Windows-visible build artifacts. Prefer `wslc`; use Docker Engine inside WSL 2 if required. Do not install Docker Desktop. Keep flashing/debug/provisioning on the Windows host in an isolated environment.

Finalize any remaining design discussion and the plan status before implementation. The first implementation milestone is the T8 COM4 ping/pong firmware and verified serial transcript, followed by battery BLE protocol verification, core web monitoring, Pico rollout, and later authenticated OTA. MQTT/periodic polling and C3 hardware validation remain later work. Preserve all confirmed requirements above and in docs/PLAN.md.

Suggested message after reboot: "WSL is installed and I have rebooted. Read docs/PLAN.md and the resume checkpoint in docs/NOTES.md, then continue with runtime validation and the first ping/pong milestone."

## Post-reboot runtime check, 2026-10-17

The user returned after installing WSL/wslc and asked to check access, then continue planning. Firmware implementation remains unstarted and no flash operation is authorized by this runtime-check request.

Observed from the agent's default restricted Windows shell, using PowerShell without the login profile:

- `wsl --version`: WSL 3.0.3.0, kernel 6.18.54.1-1; version read succeeds.
- `wslc version`: 3.0.3.0; CLI help also succeeds.
- `wsl --list --verbose`: `Wsl/EnumerateDistros/Service/E_ACCESSDENIED`.
- `wslc image list` and `wslc run --rm hello-world`: `ERROR_FILE_NOT_FOUND` before any successful container output.
- WslService and vmcompute are running. COM4 is still enumerated.
- Git is on master; the pre-reboot resume note was already an uncommitted docs/NOTES.md change before this turn's edits. Preserve it.

The user then confirmed that the exact `wslc run --rm hello-world` command prints success in their normal Windows terminal. This is direct evidence of a user-terminal versus agent-execution difference. The agent cannot currently claim container access, bind mounts, returned artifacts, or ESP-IDF build compatibility. An agent-shell access limitation is suspected; the precise cause of the wslc error has not been established. Do not tell the user to reinstall WSL or claim wslc itself is broken on this evidence. Do not treat switching to Docker Engine in WSL as a proven fix for the same access boundary.

No escalation approval was requested and no automatic approval rejection occurred. No service, ACL, sandbox policy, or system configuration was changed. Continue planning independently; actual autonomous builds need accessible runtime execution. A user-run build workflow is an explicit alternative if required, not something already chosen by the user.

## Phase 1 implementation, 2026-10-17

The user authorized phase 1 and requested that build commands be documented for manual use. Work is confined to the T8 smoke test and development tooling; no Wi-Fi/BLE/web monitoring or Pico flashing has started. One session restart interrupted preparation before any code was written; a subsequent workspace check confirmed only the committed docs existed, then implementation continued.

Implemented:

- ESP-IDF C++ project with explicit firmware version 0.1.0, ESP32 target, UART0 at 115200 baud, DIO/40 MHz flash settings, no required PSRAM, and a custom 4 MB partition table. NVS, OTA metadata, PHY data, and two 0x1e0000-byte (1.875 MiB) application slots are reserved. OTA itself and boot rollback are not enabled in this phase.
- Boot diagnostics for firmware/SDK/build identity, chip model/revision/cores, physical versus configured flash size, reset reason, and heap. UART commands are ping with optional token, status, help, and software reboot. Input size/character validation discards malformed lines through newline without echoing their contents.
- tools/build.ps1 uses the official espressif/idf:v5.5.6 image and requires a captured immutable digest before running a build. tools/container_build.py checks the actual SDK version, builds into build/ttgo-t8, and records build-environment.json. The image lock is generated on first successful pull/inspect, not invented or checked in without validation.
- tools/setup-host.ps1 creates .tools/venv, installs esptool 5.1.0 and pyserial 3.5, and records all resolved dependencies on first successful setup. Both lock files should be committed after successful verification. Python 3.14 is currently the only interpreter enumerated; package compatibility with this installation has not yet been tested.
- tools/device.py uses generated flasher_args.json to construct native esptool arguments and validates target, image containment/existence, flash bounds, and overlap. Its serial checker handles fragmented/noisy responses and stale tokens, tests parser recovery, software reboot, and COM port close/reopen, and saves timestamped transcripts. Monitor mode requests a reboot before displaying logs. README.md documents all commands and effects.

Verified from the agent shell:

- Ten unittest cases pass for host flash-plan validation and serial framing/correlation/timeouts. Python sources compile with compileall. Both PowerShell scripts parse using System.Management.Automation.Language.Parser. git diff --check passes.
- COM4 can be opened at 115200 8N1 using System.IO.Ports.SerialPort with DTR/RTS false, then closed/disposed. No unsolicited output arrived in a 500 ms window. This demonstrates port access, not a firmware response, chip identity, or a completed ping/pong test.
- wslc system info/image list still fail with ERROR_FILE_NOT_FOUND. A direct outbound registry request from host Python fails with WinError 10013 (socket access forbidden). No dependency download, container pull, firmware compilation, or flash write has succeeded or been claimed.

Pending: user-run tools/build.ps1 result (requested asynchronously); host setup with network access; image and dependency locks; actual chip/flash probe; compile/link/size evidence; USB flash; serial smoke transcript and a manual power-cycle check. Do not mark phase 1 complete until these hardware/build checks actually pass.

API references checked during implementation: [ESP-IDF v5.5.6 release](https://github.com/espressif/esp-idf/releases/tag/v5.5.6), [UART driver](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32/api-reference/peripherals/uart.html), [SPI flash physical/configured size distinction](https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32/api-reference/peripherals/spi_flash/index.html), and [esptool 5.1.0 metadata](https://pypi.org/project/esptool/5.1.0/). SDK version selection is a supported bugfix release choice; it does not imply a claim that it is the newest ESP-IDF major/minor release.

## Phase 1 verified and complete, 2026-10-17

This supersedes the pending build/hardware status in the preceding historical checkpoints. The user ran tools/build.ps1 and tools/setup-host.ps1 in a normal Windows terminal and reported both succeeded. The agent inspected the resulting lock files, build metadata, and flash images, then performed the chip probe, flash, and serial checks directly through native COM4 access.

Reproducible build evidence:

- SDK: ESP-IDF v5.5.6, target esp32, board ttgo-t8, firmware 0.1.0.
- Immutable image: `espressif/idf@sha256:bf72fe7a15c22849a9a94147301165a545fb8905d97c176cf748e3e4614cac84`, captured in tools/idf-image.lock.json and build/ttgo-t8/build-environment.json.
- App binary: 185,456 bytes of a 1,966,080-byte slot; SHA-256 `a0fa4864daae1a4693b5deb0b6c9d0185d59339343d4d71641d4d0e360e26de3` for build/ttgo-t8/batdog.bin. Bootloader: 26,000 bytes.
- Native host environment: Python 3.14 with esptool 5.1.0 and pyserial 3.5; all resolved packages are recorded in tools/host-requirements.lock.txt. `pip check` reports no broken requirements.
- First manual command attempt in Git Bash consumed unquoted Windows backslashes before PowerShell received the script path. README now uses quoted forward-slash script paths; flash/serial examples also use forward slashes.

Actual attached hardware, measured with esptool rather than inferred from a product page: ESP32-D0WD revision v1.0, dual core, 40 MHz crystal, 4 MB flash, USB CP210x bridge (VID:PID 10C4:EA60). The module's PSRAM capacity has not been probed. Firmware uses the default 160 MHz CPU setting, DIO/40 MHz flash, and no required PSRAM. It reports physical and configured flash limits as 4,194,304 bytes and initial free/minimum heap as 301,508 bytes.

Flash succeeded at 460800 baud on COM4, writing generated bootloader/partition/OTA-initialization/app images with each write hash-verified. No full-chip erase was performed. The serial checker passed at 115200 8N1: plain ping, twenty unique tokenized pings split around a software reboot, unknown-command/invalid-token/overlong-line rejection and recovery, an explicit ready banner after reboot, then COM4 close/reopen and another correlated ping. The user physically unplugged/reconnected the T8 USB cable, confirmed completion, and the agent reran the full checker successfully against the application retained in flash. Total batched tokenized pings across the two runs: forty, plus synchronization and recovery checks.

Representative captured responses:

```text
status board=ttgo-t8 uptime_ms=3800 heap_free=301508 heap_min=301508
pong recovered
rebooting
ready board=ttgo-t8 firmware=0.1.0 protocol=1
pong reopened
PASS 20 tokenized pings, parser recovery, software reboot, and port reopen
```

Local evidence (ignored build output): build/ttgo-t8/flash-phase1.log, build/ttgo-t8/serial-phase1.log, and build/ttgo-t8/serial-phase1-power-cycle.log. The initial power-on banner after physically reconnecting was not captured because the host attached afterward; successful pre-reboot pings and status establish that the app booted before the checker requested its subsequent software reset.

Observed diagnostic detail: one ESP-IDF startup SPI-flash line is cut short where UART0 is reconfigured before the application banner. Application diagnostics, ready, and command/reply lines are intact and all checks pass. For a later firmware revision, consider draining the ROM console TX before changing UART configuration if preserving every early SDK log line is useful. No phase-1 functionality depends on that early partial SDK line.

Remaining environment limitation: agent wslc execution is still unavailable, but user-run builds are now verified, their artifacts are accessible to the agent, and native flashing/serial debugging works. No need to reinstall WSL or change runtime on this evidence. Phase 2 BLE/battery protocol work has not started, and the next firmware will still need the documented manual build unless agent container access changes.

## Agent container-access diagnosis, 2026-10-18

Read-only checks identify a dedicated restricted sandbox account and `[windows] sandbox = "elevated"` in the Codex config. Installed CLI version is 0.163.0. `wslc version` succeeds, but image listing still returns ERROR_FILE_NOT_FOUND and WSL distribution enumeration returns E_ACCESSDENIED. The complete ESP-IDF build succeeded in the normal user terminal, which points to the separate sandbox context.

The [official Windows sandbox documentation](https://learn.chatgpt.com/docs/windows/windows-sandbox) describes MXC as the recommended implementation on compatible devices, using process isolation without additional sandbox accounts. It documents a one-command compatibility probe with `codex -c windows.sandbox=mxc sandbox --include-managed-config --permission-profile :workspace -- <command>`, and `[features] prefer_mxc = true` to prefer it with legacy fallback. Recommended next diagnostic is to run that scoped probe against wslc image listing in the user's normal PowerShell terminal before changing persistent configuration. MXC startup alone would not establish wslc access; test the actual image-list operation. Availability and managed-policy compatibility remain to be verified, and MXC is not yet a proven fix for this workspace.

No Codex settings, account/ACL rules, sandbox policies, or WSL services were changed by the agent. The current session cannot change its own enforced sandbox. Keep the verified user-run build path available while evaluating a supported alternative execution context.

## Phase 2 implementation started, 2026-10-18

The user reported that the suggested MXC probe also returned E_ACCESSDENIED and explicitly deferred that investigation. Do not resume WSL/sandbox troubleshooting unless asked. The user authorized the next firmware phase; continue with the already working manual container build and native agent flash/serial access.

Firmware 0.2.0 adds a NimBLE central/observer worker with one connection, scan/query/status serial commands, a 32-entry volatile discovery cache, explicit selection by scan index, and bounded stage timeouts/cleanup. Discovery preserves scan-response names and UUIDs, address type, manufacturer ID, RSSI, and connectability. If capacity is reached, likely batteries replace non-battery entries. Candidate hints use advertised FFE0, manufacturer 0x585a, or known Redodo 12 V names; they are not proof of protocol compatibility. No automatic connection is attempted during scans.

Queries discover services and characteristics, find the FFE1 notification CCCD, subscribe, and emit only the telemetry request `000004011355aa17` to FFE2. No arbitrary battery command API, BMS controls, phone pairing workaround, or unknown command probing is implemented. Notifications and reconstructed complete frames are captured separately. A generation cookie rejects stale callbacks; unconfirmed disconnect cleanup faults the worker until reboot. The UART task remains separate and host captures verify a concurrent ping during each BLE operation.

The pure redodo_protocol module handles bounded stream reassembly independently of notification boundaries, checks the 0000/019355aa status signature, one-byte payload length plus header/checksum, additive checksum, minimum field length, and conservative 4S pack plausibility. It searches complete candidates so a truncated long-length prefix cannot conceal a later valid frame. It never updates the output sample on decode failure. Current/capacity/temperature/flags are provisional until compared with actual RG24 data; zero temperature slots are not a reliable sensor count. Unsupported frames retain raw captures for investigation, rather than being silently interpreted as valid readings.

Protocol facts were checked against the [aiobmsble Redodo implementation](https://raw.githubusercontent.com/patman15/aiobmsble/main/aiobmsble/bms/redodo_bms.py) and its [base decoder](https://raw.githubusercontent.com/patman15/aiobmsble/main/aiobmsble/basebms.py), plus the [bmsmon protocol description](https://github.com/mkeguy106/bmsmon/blob/main/CLAUDE.md). The implementation is original code, not a vendored copy; referenced layouts were read on 2026-10-18 and actual captures will establish the supported profile. ESP-NimBLE initialization/API usage follows the [ESP-IDF v5.5 central example](https://github.com/espressif/esp-idf/tree/v5.5/examples/bluetooth/nimble/blecent); the actual runtime/compiler source remains pinned by the existing v5.5.6 container digest.

The build helper now runs independent C++ protocol tests in the container and regenerates generated sdkconfig from checked-in defaults every time. This deliberately avoids a stale phase-1 CONFIG_BT_ENABLED=n overriding the new BLE defaults. Manual menuconfig changes to build output are not persistent configuration; change sdkconfig.defaults instead. UART startup now drains pending ROM console TX before reconfiguration to preserve the early SDK log line noted in phase 1.

Host verification so far: fourteen unittest cases pass, including asynchronous BLE completion ordering, UART responsiveness markers, raw capture preservation, and busy rejection, plus the previous flash/serial checks. Python compileall and git diff --check pass. C++ tests and ESP-IDF compile await the requested manual build. The still-flashed firmware is 0.1.0 until that succeeds and the agent uploads 0.2.0. No real battery scan, query, raw capture, or app comparison has yet been performed.

### First phase-2 build diagnosis, 2026-10-18

The user's build reached final linking after compiling the BLE and protocol sources. The container helper also passed its native C++ protocol tests before invoking ESP-IDF. The only compiler warning in the saved build output was the deprecated `esp_rom_uart_tx_wait_idle` call; the final link failed because its legacy ROM alias references an undefined `uart_tx_wait_idle`. Replaced that call and its header with `esp_rom_output_tx_wait_idle` / `esp_rom_serial_output.h`, as recommended by the pinned SDK's warning. The partial link map independently shows that SDK startup already uses the replacement, provided by `libesp_rom.a(esp_rom_uart.c.obj)`. No SDK upgrade or container change is required for this source correction.

The long linker invocation is one command, followed by one underlying symbol error and cascading Ninja/Python failures. The component-directory notice and dependency-lock notices at configuration time are informational. Rebuilding through `tools/build.ps1` is still required to confirm the correction; do not flash the old phase-1 binary left in the output directory by this failed build.

The next build exposed an error in that correction: `esp_rom_serial_output.h` belongs to a newer SDK layout and is absent from this image. The [release/v5.5 header](https://raw.githubusercontent.com/espressif/esp-idf/release/v5.5/components/esp_rom/include/esp_rom_uart.h) declares the replacement `esp_rom_output_tx_wait_idle` in the original `esp_rom_uart.h`. Restored that include while retaining the replacement function. This supersedes the header recommendation above; compilation/linking still await the next real container build.

`tools/build.ps1` now tees streamed output and failures to `build/<board>/build.log`, replaced on each invocation. Native stderr is normalized to text before logging so Windows PowerShell 5.1 does not prematurely stop on a diagnostic written to stderr; native exit codes remain explicitly checked. No build, SDK, or flashing authorization changes are implied by logging.

All seventeen host tests pass, including three new tests invoking the actual build wrapper through Windows PowerShell with an isolated simulated `wslc.cmd`. They verify stdout/stderr in both console and file, successful exit despite stderr diagnostics, nonzero exit on native failure or missing artifacts, and replacement of the previous log. These checks require no real container access and do not establish firmware compilation success.

### Phase-2 build, flash, and discovery verified, 2026-10-18

The next user-run build succeeded after restoring `esp_rom_uart.h` and retaining `esp_rom_output_tx_wait_idle`. Inspected `build.log`, build-environment.json, and the app image using native esptool: firmware 0.2.0, ESP-IDF v5.5.6, ESP32, DIO/40 MHz/4 MB, valid image checksum and validation hash. The app occupies 526,224 bytes of a 1,966,080-byte slot (73% free). App SHA-256: `8eb74c832cb694a06d87ce899fb19fc49cef4327817cbb782a4acc4f6bb94df9`.

Agent flashed COM4 at 460800 baud with all written image hashes verified, then ran the serial smoke check: twenty tokenized pings, malformed/oversized-input recovery, software reboot, and port reopen passed. Reboot boot output confirms 0.2.0, BLE ready, and complete early SDK log lines. Runtime free heap before the reboot test was 190,664 bytes with BLE initialized; the earlier 236,480-byte boot log precedes BLE resource allocation. One SDK `phy_comm` warning (`Clear the flag of Bluetooth before it's set`) appeared during requested software reboot; reboot, BLE initialization, and subsequent scanning succeeded. Its cause has not been diagnosed. Logs: `flash-phase2.log` and `serial-phase2.log` under build/ttgo-t8.

An active eight-second scan completed successfully in 8,492 ms including result output. The concurrent tokenized ping returned during scanning. The 32-entry discovery table filled; 41 advertising reports were dropped at capacity (this is not a count of unique missing devices). Four connectable candidates advertised service FFE0 and manufacturer ID 0x585a. The user subsequently confirmed that all four belong to them and battery/phone preparation is ready.

Per the user's request, the battery inventory (names, addresses, current scan indices, and signal snapshots) lives separately in `.local/batteries.local.txt`, ignored by Git. Do not duplicate that inventory in tracked docs. Captures: `ble-phase2-scan.json` and `serial-phase2-scan.log`, also ignored as build output. Indices apply only to the current in-memory table. One confirmed nearby battery is selected for the first read; the user's repeated closest-battery identifier does not establish the second closest identity. Actual decoder compatibility, sample meanings, repeated reconnect behavior, and app comparisons remain unverified.

### First real GATT read and receive-buffer correction, 2026-10-18

Three sequential attempts selected the confirmed nearby battery. The first connection failed after about 491 ms with disconnect reason 574; the worker remained usable. The next two attempts connected, discovered FFE0 handles 14..22, FFE1 notification value handle 16 and CCCD 17, FFE2 write handle 19, and FFE3 value handle 21. CCCD subscription and the known status-request write succeeded. Notifications arrived afterward (seven and twelve respectively), but the firmware recorded each as zero bytes, so both attempts timed out after about 9.2 seconds including discovery and cleanup. Disconnect completed, the next attempt could reconnect, and concurrent UART ping succeeded on every attempt. Captures: `serial-phase2-read-first.log` and `ble-phase2-read-first.json`. No sample was decoded or validated.

The receive handler used `OS_MBUF_PKTLEN`, which requires a packet header and must not be assumed valid for every notification payload. Changed it to `os_mbuf_len`, measuring the actual chain before bounded `os_mbuf_copydata`, with a null-buffer guard and a first-notification diagnostic reporting head/chain length and packet-header presence. The [upstream mbuf API](https://raw.githubusercontent.com/apache/mynewt-core/master/kernel/os/include/os/os_mbuf.h) documents this distinction. A rebuild and hardware retry are required to confirm whether this explains the empty captures.

An additional SDK message reported dropped ATT opcode 0x02 (MTU exchange request). Current configuration disables the peripheral role and consequently GATT server support. Notifications still arrived at the default MTU; no change to MTU/server configuration is made until the buffer correction is tested, keeping that observation separate from the empty-payload diagnosis.

### Receive-length hypothesis tested; MTU handler correction prepared, 2026-10-18

The user's corrected build succeeded. App image: 526,480 bytes, SHA-256 `7d8449127b87daa09ea39808b1de2a4bebd2c1e2b50c431844e7c180fd591dd0`. Agent flashed it with hash verification and repeated the full serial smoke check successfully. A new scan found three of the four known batteries; the fourth was not seen in that scan. Current temporary indices are recorded in the ignored local reference. Logs/captures use the `phase2-rxfix` prefix under build/ttgo-t8.

On the selected nearby battery, two attempts connected/subscribed and received 17 and 6 notifications, respectively; both timed out in about 9.4 seconds. A third attempt failed to establish its connection after 411 ms. A single attempt on a second user-confirmed battery connected/subscribed and received 27 notifications, also timing out. All concurrent pings passed. The new diagnostic reports `head=0 chain=0 packet_header=1`: payloads are genuinely empty at the callback, and changing how the chain length is measured did not resolve them. No sample or valid raw frame was captured. Checking the SDK event layout found no alternate payload field; a stale example comment mentioning attr_data is not an API declaration. Memory optimization has not been established as the cause.

Both batteries also sent ATT opcode 0x02, which the current stack dropped because no handler was compiled. The [Espressif ATT dispatch table](https://raw.githubusercontent.com/espressif/esp-nimble/nimble-1.6.0-idf/nimble/host/src/ble_att.c) gates incoming MTU requests on BLE_GATTS. The [ESP-IDF 5.5 Kconfig](https://raw.githubusercontent.com/espressif/esp-idf/release/v5.5/components/bt/host/nimble/Kconfig.in) makes GATT server support depend on the peripheral role. Firmware 0.2.1 therefore compiles both capabilities so incoming MTU requests can be answered. Application behavior remains outgoing connections only: there is no advertising start or battery-control service. Added negotiated-MTU event logging and the actual ATT MTU alongside each status request. This corrects an observed missing protocol handler; its effect on empty notifications remains a hypothesis until the next hardware run.

The build helper now saves selected headers and ATT sources from the pinned SDK to ignored build/ttgo-t8/sdk-reference. This enables precise local source inspection despite unavailable agent access to wslc, and avoids selecting a header based only on a newer SDK's web source. The 0.2.1 rebuild has been requested while notes are updated; do not claim that version flashed or telemetry validated yet.

### Firmware 0.2.1: MTU exchange and real telemetry verified, 2026-10-18

The next user-run build succeeded. Inspected the app identity and flashed COM4 with all written images hash-verified, then repeated the full serial smoke check successfully. App size is 543,968 bytes (about 28% of its 1,966,080-byte slot); app SHA-256 is `a9345743a54025547da78ca19f50052c423215d97a31cef159ace998f2309d48`. Selected pinned SDK headers and ATT implementation files are now available under build/ttgo-t8/sdk-reference; direct inspection confirms that incoming MTU requests are gated on GATT server support. The first reflash scan found three known batteries; the fourth was absent again. Current identities/indices and per-battery readings are retained only in the ignored reference/captures.

Battery-initiated MTU negotiation now succeeds with ATT MTU 131. Every successful status request received one 105-byte notification, reconstructed as one valid frame with zero discarded bytes. The existing checksum/signature/plausibility checks and four-cell decoder accepted all ten successful responses. Removing the missing-MTU-handler condition coincided with elimination of empty payloads on the tested batteries; the earlier chain-length change alone did not resolve them. No further payload-layout workaround was required.

Across thirteen attempts on three batteries, ten succeeded in 1,544–2,188 ms including connect, GATT discovery, subscription, response, and disconnect. Three failed during connection establishment (SDK disconnect reason 574), before a status request was sent; no telemetry read timed out after a successful connection. Concurrent UART ping succeeded on all thirteen attempts. Two initial batches each had two successes and one connection failure. A follow-up alternating-battery run with two-second gaps had five successes and one connection failure, so immediate reconnect timing alone does not explain the failures. Radio conditions or battery behavior remain possible, unconfirmed explanations. After that run, BLE status was initialized=1, synced=1, busy=0, faulted=0, with free heap 188,912 bytes and minimum heap 186,872 bytes. This is a brief recovery check, not a sustained leak/stability test.

Observed sample sets (still provisional until app comparison): SOC 100/100/68%; pack voltage about 13.788/13.868/13.136 V; current zero on all three. Cell sums agree with pack voltage. Two temperature slots were nonzero (21/22, 23/23, and 19/20 degrees); the remaining three slots were zero and their physical meaning remains unverified. Reported raw SOH was 100 or 101, reinforcing that it must not yet be labeled as a validated percentage. Reported capacity fields were 105 Ah on two nominal 100 Ah packs and about 101.68 Ah on the third; field semantics/calibration are not confirmed. Raw heater/status/balancing fields must remain raw. Zero-current captures cannot establish current polarity.

Evidence files under build/ttgo-t8: flash-phase2-mtu.log, serial-phase2-mtu.log, ble-phase2-mtu-scan.json, ble-phase2-mtu-read.json, ble-phase2-mtu-second.json, ble-phase2-mtu-spaced.json, and ble-phase2-mtu-third.json, plus matching serial transcripts. A mixed-result repeated-read batch deliberately returns failure while preserving valid samples and every failed attempt. No automatic retry was silently added. Worker retry/backoff behavior remains a later implementation decision; preserve one-connection cleanup guarantees when adding it.

All ESP32 BLE operations have now finished and disconnected. Asked the user to re-enable phone Bluetooth and compare at least two batteries in Redodo (SOC, voltage, temperatures, and current/cells if shown). Phase 2 is not marked complete while that comparison and interpretation of provisional fields remain pending.

### User app comparison, aliases, and current-direction test, 2026-10-18

The user supplied Redodo readings for all three queried batteries: SOC 100/100/68% and voltage 13.8/13.9/13.1 V. These agree exactly for SOC and when ESP32 voltage is rounded to the app's one-decimal display. This verifies agreement at display precision, not calibrated accuracy, temperature interpretation, or capacity/SOH semantics. The user's friendly app names and app-visible serial suffixes differ from the physical/advertised identifiers. Saved that mapping only in ignored `.local/batteries.local.txt`; always consult it and use friendly app name plus app-visible suffix when requesting phone checks. Do not duplicate the private inventory in tracked docs.

Custom friendly names have not appeared in the observed BLE advertisements or decoded 0x13 status response. Treat them as user aliases saved in Batdog's future persistent registry and keep advertised identity separate. This observation does not establish whether Redodo stores the aliases only on the phone, in an account, or in another battery field not queried by our telemetry request.

The user requires Charging/Discharging/Idle on the overview and suggested deriving it from current direction. The [Redodo reference decoder](https://raw.githubusercontent.com/patman15/aiobmsble/main/aiobmsble/bms/redodo_bms.py) reads signed 32-bit current at offset 48 in milliamps, as our decoder already does. Its [shared calculation](https://raw.githubusercontent.com/patman15/aiobmsble/main/aiobmsble/_sample_calc.py) interprets positive current as charging and negative as discharge. Use signed current with a small zero deadband, explicit Unknown for missing data, and a separate stale indication for cached activity. A charge/discharge enable flag is not evidence of actual current flow; a failed read must not become fresh Idle.

The user then placed both backup batteries into known discharge and confirmed readiness after the requested phone disconnection. One battery returned -4.464 A at 13.732 V and 99% SOC, then -4.971 A at 13.640 V and 99% in a later read. This confirms negative current represents discharge on the tested battery. The other returned 0 A in two samples (13.783 and 13.785 V), so its measured activity was Idle at those instants despite the user's intended discharge setup. No separate charging flag was needed to recognize the nonzero discharge. The app's numeric nonzero current was not supplied, so scale agreement has not been compared; a positive charging capture remains untested. Firmware 0.2.1 retains its conservative provisional-field markers pending the next implementation update.

Evidence under build/ttgo-t8: ble-phase2-discharge-backup1.json, ble-phase2-discharge-backup2.json, ble-phase2-discharge-confirm.json, and matching serial logs. Four of six attempts succeeded; two connection-establishment failures recovered without a stuck worker. All concurrent pings passed, and every successful response passed the existing frame/decoder checks. ESP32 queries are finished and disconnected. No firmware/BMS-setting writes were added for this validation; changes this turn record results, local aliases, and the required overview behavior.

### Session handoff, 2026-10-18

The user agreed that phase 3 is next, beginning with persistent USB serial Wi-Fi provisioning, followed by registration, the web monitor, and bounded connection recovery. They then requested a break and durable handoff before implementation. Created `docs/RESUME.md` and linked it from README/PLAN. The snapshot records current code/hardware/tooling, working manual build/flash commands, measured protocol behavior, MTU fix, provisional fields, privacy/reference-file requirements, and the exact next step. No phase-3 implementation or further device operation was started during handoff. Outstanding protocol checks can proceed alongside phase 3, with appropriate per-field verification.

The user's local alias/serial/address reference remains in Git-ignored `.local/batteries.local.txt`; raw test evidence and generated artifacts remain ignored under build/. They survive a session restart in this workspace but are not part of a fresh clone. Latest implementation is already in the user's `4e0873e` commit (`phase 2 - wip`); the subsequent documentation edits and new handoff are saved locally but not committed by the agent. Recheck repository status on resume because the user may commit during the break. Do not resume deferred WSL/sandbox troubleshooting.

### Session resumed: room change and fourth battery tested, 2026-10-20

The user resumed work and requested discovery after moving rooms, preferring the two newly nearby batteries. They supplied the fourth battery's friendly name and app serial suffix; that mapping and all per-battery identities/results are saved only in ignored `.local/batteries.local.txt`. COM4 remains the CP210x port. A fresh scan found all four previously confirmed addresses; signal snapshots were -62/-77 dBm on the preferred pair and -89/-91 dBm on the backup pair. The user confirmed phone-app disconnection/Bluetooth off before telemetry tests.

Each preferred battery passed three of three reads, with concurrent serial ping successful on all six. Successful operations took 1,402–1,669 ms. The previously tested 100 Ah pack reported 68% and 13.136 V; the previously unqueried nominal 50 Ah pack reported 25% and 13.020 V. Both reported zero current, four plausible cells whose sum matches pack voltage, and two nonzero temperature slots. The nominal 50 Ah pack's capacity fields were 13.27 and 52.5 Ah; their semantics remain provisional. No firmware modification was needed: the decoder's four-cell/plausibility rules do not impose a fixed 100 Ah capacity. This extends real-hardware protocol evidence to all four known batteries, without claiming every hardware revision is supported. These latest readings have not yet been compared against the phone app.

Evidence is under build/ttgo-t8: ble-resume-20261020-scan.json, ble-resume-20261020-itcentral.json, ble-resume-20261020-small50ah.json, and matching serial-resume-20261020-*.log. Current scan indices are volatile. All queries completed and disconnected; no test read was attempted against the weak backup pair.

The user explicitly reopened the wslc investigation and requested a separate agent/task for direct interaction. A user-visible task titled `WSLC access troubleshooting` was created (thread ID `01a15aaf-95f5-7c40-948b-37b19e67e96f`), coordinated by subagent wslc_access. It owns only that investigation and may save final findings in docs/WSLC.md; the main task continues battery/firmware work and will verify any claimed restoration of its own wslc access. Do not treat normal-user terminal success alone as proof of agent-side access. The former blanket deferral and no-delegation checkpoint notes are superseded for this specific user-authorized investigation.

### wslc outcome and first phase-3 implementation, 2026-10-20

The separate task finished its requested narrow investigation: user-confirmed MXC command startup passed, but an absolute-path wslc image-list command under the same managed workspace policy returned E_ACCESSDENIED. No configuration/service/ACL changes or restart were performed. The parent independently reran `wslc image list` and still received ERROR_FILE_NOT_FOUND. Agent-side runtime access is not restored; use the known user-run build workflow. Full findings and supported further options are in docs/WSLC.md. The user can continue in that separate task if desired, but normal-user success or MXC startup must not be represented as agent build access.

Phase-3 sources now target firmware 0.3.0, beginning with USB serial Wi-Fi setup rather than the HTTP page. `wifi_network.cpp` uses the ESP-IDF default event loop for Wi-Fi lifecycle, NVS save/apply/forget operations, IP events, and bounded-backoff reconnection. A one-shot ESP timer posts nonblocking retry/watchdog events; a deadline guard rejects stale timer events after reconfiguration. A mutex protects UART-visible status and the single pending configuration. UART staging has a 60-second expiry and correlation token; SSID and password are separate base64 fields that fit the existing 127-byte command limit, including a full 64-digit PSK. No raw credential line is echoed. Input/staging/configuration temporary buffers are explicitly cleared, and the Wi-Fi SDK retains its required runtime copy.

Persist one validated, versioned credentials blob in a separate `batdog_wifi` NVS namespace. The SDK's Wi-Fi storage is RAM so there is no second SDK-managed persistent copy. Restore does not rewrite flash on every boot. Missing/invalid storage is reported without automatic erasure. WPA2/WPA3 Personal is the initial supported authentication scope; replacing credentials and explicit forget remain available over USB even after authentication failures. Standard NVS is unencrypted, consistent with the earlier agreed physical-access threat boundary.

`tools/wifi.py` prompts interactively with hidden password input, refuses getpass echo fallback, accepts no credential argv options, and suppresses all raw serial RX/TX instead of creating a transcript. Only selected public status fields and fixed diagnostic messages are printed; arbitrary device error text/exceptions are not reflected. The helper tolerates an asynchronous completion preceding its accepted acknowledgement, correlates tokens, cancels unfinished staging on errors, and distinguishes successful credential save from completed network connection. A helper timeout does not erase the saved configuration or stop device retries.

All 27 host tests pass (the previous 17 plus ten Wi-Fi privacy/framing/validation cases). Python compileall and git diff --check pass. Implementation/API checks used the official [ESP-IDF 5.5 station example](https://raw.githubusercontent.com/espressif/esp-idf/release/v5.5/examples/wifi/getting_started/station/main/station_example_main.c), [Wi-Fi API](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32/api-reference/network/esp_wifi.html), [NVS API](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32/api-reference/storage/nvs_flash.html), and [timer API](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32/api-reference/system/esp_timer.html). The compile request has been sent to the user; real ESP-IDF compilation, unconfigured boot, provisioning, persistence after power loss, failed-auth recovery, and Wi-Fi/BLE coexistence remain unverified. The board still runs 0.2.1. No Wi-Fi credential has been requested in conversation or stored in repository files. Registry and HTTP UI implementation remain next after this increment.


### Agent SSH build verified and first phase-3 image built, 2026-10-22

The user continued the isolated WSLC investigation and supplied the final operating summary in WSLC.md. The main agent independently ran `tools/ssh_builder.py probe` successfully (BATDOG_BUILDER_OK, builder, ESP-IDF v5.5.6), then built the actual 0.3.0 sources over the restricted loopback SSH service. Direct wslc access is still unavailable; this is a verified agent build route through the user-started container. No sandbox configuration, ACL, SDK ownership, or container recipe was changed. Firmware has not been flashed; the last verified board image remains 0.2.1.

Two ordinary-user build compatibility issues were resolved in tools/container_build.py. First, legacy output was owned by root (directories 0755/files 0644), so builder uid/gid 1001 could not update SDK-reference files. Preserved the entire old output tree at `build/history/legacy-root-20261022T200400322Z`, created a fresh Windows-visible writable build directory, and copied previous log/telemetry capture files back for reference. No old firmware/CMake cache was copied into the fresh active directory. Second, ESP-IDF component manager tried to create mutable root-managed-component locks below read-only /opt/esp. The helper now uses builder's ~/.espressif-batdog for writable bookkeeping, with read-only links to the same installed tools/Python/constraints. Root-run legacy builds retain their existing writable SDK path. Git's root-owned OpenThread repository warning is addressed with process-local safe.directory entries for the exact pinned SDK repositories, preserving existing Git environment entries; there is no wildcard/global trust change.

The first complete compile reached linking but overflowed instruction RAM by 2,496 bytes with Wi-Fi and BLE both enabled. Disabled CONFIG_ESP_WIFI_IRAM_OPT and CONFIG_ESP_WIFI_RX_IRAM_OPT in checked-in sdkconfig.defaults. These optional Wi-Fi throughput optimizations consume instruction RAM; the monitor favors memory headroom over peak throughput, consistent with Espressif's [IRAM reduction guidance](https://docs.espressif.com/projects/esp-idf/en/v5.5.2/esp32/api-guides/performance/ram-usage.html). Retained the BLE peripheral/GATT-server support required by the verified battery-initiated MTU negotiation. This changes firmware memory placement and requires the planned Wi-Fi/BLE coexistence checks on hardware.

Successful build ran 2026-10-22 20:09:07 to 20:11:08 UTC, exit 0. Complete stdout/stderr: `build/ttgo-t8/build-ssh-20261022T200907230788Z.log` (128,860 bytes), SHA-256 c9c18f41df233ed4dec1d225c0f15243140d5f57a84fc0fd90c8acd57968aef7. Current build-ssh.log matches it byte-for-byte. No compiler warning/error/fatal diagnostic was found in the successful transcript. SDK source paths containing "deprecated" are ordinary compile progress, not warning diagnostics. Earlier failures remain in build-ssh-20261022T200050763Z.log (root-owned SDK reference), build-ssh-20261022T200210188Z-permissions.log (ownership diagnostics), build-ssh-20261022T200410593Z.log (SDK cache), and build-ssh-20261022T200553851Z.log (IRAM overflow).

Windows esptool image-info independently validated project batdog / app 0.3.0 / ESP-IDF v5.5.6, ESP32, 4 MB/DIO/40 MHz, checksum and image validation hash. Application size is 1,048,784 bytes (0x1000d0), SHA-256 eb341f2cbfe0c3f73dfb1c5341e8bb36dbcc6489c0eed04d56213891241f8b69. Each 0x1e0000-byte OTA slot has 0xdff30 bytes (47%) free. Native Windows flash_arguments validation passed for all generated images/offsets without opening COM4. Adjacent `build-ssh-20261022T200907230788Z-image-info.txt` and `-artifacts.json` retain image inspection, all flash-image hashes/sizes, source hashes, and the not-flashed marker. Build environment metadata records the pinned official SDK digest.

The SSH client now writes line-buffered latest and dated UTF-8 logs directly from merged remote stdout/stderr, plus per-run JSON with UTC start/end and exit code. This preserves every attempt automatically; client interruption leaves exit code unknown/null. Extended the existing failure/stale-artifact test to verify a later build cannot overwrite the failed run's archive. All 44 Windows host tests passed, including Wi-Fi privacy/correlation cases and SSH host-key/key-separation/command restrictions. Native C++ protocol tests passed inside the actual container build. README, PLAN, RESUME, and WSLC summary record the working commands and current validation boundary. Next: flash and test unconfigured boot, hidden-password USB setup, standalone persistence, failed-auth recovery, and BLE coexistence; battery registry/HTTP remain unimplemented.


### Builder reconnected and 0.3.0 flashed, 2026-11-14

After the user's break, the agent enumerated the CP210x bridge on COM4 (matching previous checkpoints) and tried the documented builder probe. SSH was reachable but rejected the existing agent key. prepareagent reused the same identity without rotation; after the user ran the documented AuthorizeAgent action in their normal terminal, the authenticated probe passed again (BATDOG_BUILDER_OK, builder, ESP-IDF v5.5.6). The existing artifact and source hashes matched the October successful build manifest, and native flash-plan checks passed. No rebuild, firmware-source change, or container recipe/sandbox/ACL change was necessary.

The user authorized continuing. The agent confirmed ESP32-D0WD revision 1.0 / 40 MHz crystal / 4 MB flash on COM4, then flashed 0.3.0 at 460800 baud. All four programmed images passed esptool hash verification; there was no whole-flash/NVS erase. The application still matches SHA-256 eb341f2cbfe0c3f73dfb1c5341e8bb36dbcc6489c0eed04d56213891241f8b69. Flash transcript: build/ttgo-t8/flash-phase3-wifi-20261114T082952571210Z.log.

Serial smoke passed all 20 tokenized pings, malformed/oversized-input rejection and recovery, software reboot with the 0.3.0 banner, and serial-port reopen. After driver initialization the first status showed free_heap=125840 and heap_min=125652 bytes; these are brief observations, not a sustained memory/leak test. The SDK emitted one phy_comm warning immediately before software reset (Clear the flag of Bluetooth before it is set); no panic or boot failure was observed. Preserve this observation rather than claiming a warning-free runtime. Transcript: build/ttgo-t8/serial-phase3-wifi-smoke-20261114.log.

The privacy-preserving Wi-Fi status helper returned available=true, configured=false, state=unconfigured, empty IP, disconnect_reason=0, retry_in_s=0. The device is ready for first USB Wi-Fi setup. COM4 was closed and the user was asked to run the interactive hidden-password helper in their own terminal. No real credentials were collected or recorded, and network setup/persistence/coexistence have not yet been verified. The separate ignored validation-phase3-wifi-20261114.json records today's hardware state; the original build manifest's not-flashed marker remains historical evidence of the October build inspection. No BLE scan/read was started during this validation.


### Private Wi-Fi setup and software-reboot persistence verified, 2026-11-14

The user ran tools/wifi.py setup locally with hidden password input and supplied only its public result: credentials saved, available/configured true, connected, LAN IP assigned, disconnect_reason=0, retry_in_s=0. No password was shared. The agent re-enumerated COM4 and independently verified connected status using PrivateTranscript, which suppresses raw serial traffic. Network identifiers/IP observations stay in ignored validation files rather than tracked setup examples.

Without re-provisioning, the agent requested a software reboot, verified the 0.3.0 ready banner, and polled public Wi-Fi status while sending correlated serial pings. Saved credentials restored and the device reconnected 2.333 seconds after ready; all five pings passed. The assigned IP was unchanged during this test, which does not imply a static-address guarantee. Post-reconnect status reported free_heap=121584, heap_min=117472 bytes. This verifies NVS persistence through software restart and a real DHCP connection, not physical power-loss persistence or sustained memory stability.

Evidence: build/ttgo-t8/wifi-reboot-20261114.json and updated validation-phase3-wifi-20261114.json. No firmware-source change or additional flash was needed. COM4 was closed; the user was asked for a physical unplug/reconnect and nearby-battery/phone-Bluetooth readiness. Wait for their reply before treating the power cycle or phone disconnection as performed. Remaining Wi-Fi checks: actual power loss, BLE telemetry while connected, and failed-authentication recovery. Registry/HTTP remain next after this increment's validation.


### Physical power-loss persistence and BLE/Wi-Fi coexistence, 2026-11-14

The user confirmed readiness after unplugging/reconnecting the T8 and disconnecting phone Bluetooth. The agent re-enumerated the CP210x bridge on COM4 and observed available/configured=true, connected, a LAN IP assigned, reason=0 and no retry. No setup command was sent after power loss. This verifies saved credentials survive a real physical power cycle, extending the earlier software-reboot result. Evidence: ignored build/ttgo-t8/wifi-power-cycle-20261114.json.

A fresh BLE scan with Wi-Fi connected rediscovered all four known battery identities; RSSI snapshots were weak (-83 to -89 dBm). A local ignored hardware harness sampled public Wi-Fi status and correlated UART heartbeats about twice per second during BLE operations, retaining structured devices/notifications/frames/samples and suppressing raw serial traffic. Three reads of one preferred pack succeeded. The other had one connect_failed result (615 ms), then two valid reads. The five successful firmware operations took 1553-2255 ms. There was no stuck worker: final BLE status initialized=1 synced=1 busy=0 faulted=0. All 34 observed Wi-Fi states were connected, and all 34 heartbeats replied across scan plus read attempts. This does not exclude an unsampled short disconnect or establish sustained stability; one transient BLE connection failure remains explicit rather than being hidden by retries.

Final free heap was 120716 bytes, minimum 118624; the last two read batches ended at the same values. SOC/current/voltage/cells and other provisional fields decoded on both preferred packs; their aliases, addresses, volatile indices, and individual readings are saved only in ignored .local/batteries.local.txt. No app comparison for these new readings or BMS-setting write was performed. Queries completed, COM4 closed, and the user was told phone Bluetooth can be re-enabled.

Evidence under build/ttgo-t8: ble-wifi-coexist-scan-20261114T084420439039Z.json, ble-wifi-coexist-read-20261114T084439012183Z.json, ble-wifi-coexist-read-20261114T084454229696Z.json, wifi-ble-validation-summary-20261114.json, and the updated validation-phase3-wifi-20261114.json. The mixed-result read batch deliberately exits unsuccessfully; the scan and first read batch pass. The local evidence harness is check_coexistence-20261114.py under the same ignored output directory and is not a firmware/build dependency.

Added a host-only tools/wifi.py check-recovery command for the remaining authentication-failure validation without collecting the user's password in agent tools/chat. It uses the existing private USB transport and reads the already connected SSID internally. The user enters their known working password at the hidden local prompt. The helper verifies those credentials before generating a wrong password; it checks serial responsiveness while waiting for an authentication/handshake failure, then restores the verified credentials in a finally block, including timeout, partial command failure, and Ctrl+C. It waits for reconnection and cannot report PASS if restoration times out or only a missing-access-point failure was observed. A typo during initial verification or abrupt termination can still require setup; README documents the concrete behavior.

Authentication reasons 15, 202, and 204 follow the pinned [ESP-IDF v5.5.6 Wi-Fi reason definitions](https://raw.githubusercontent.com/espressif/esp-idf/v5.5.6/components/esp_wifi/include/esp_wifi_types_generic.h). All 51 host tests pass, including seven added cases covering recovery completion, serial checking, partial failure, timeout, Ctrl+C, disconnected precondition, and incorrect initial password. Existing privacy and hidden-input tests remain green. Python compileall and git diff --check pass. The actual wrong-password check has been requested from the user and remains pending; no claim of hardware authentication-failure recovery is made yet. Firmware remains 0.3.0 unchanged; registry/HTTP are next after this check.


### Wi-Fi recovery completed; monitor implementation started, 2026-11-14

The user ran the private check-recovery command and reported authentication/4-way-handshake failure reason 15, three responsive serial checks, verified-credential restoration, PASS, and connected status with no disconnect error. The agent independently confirmed connected/configured status on COM4 afterwards. Together with prior software/physical restart and BLE coexistence checks, this completes the first Wi-Fi increment's hardware validation. No password was supplied to agent tools/chat. The board still runs 0.3.0 while the next increment is built.

The in-progress 0.3.1 implementation extends the existing single BLE worker with typed completion results/address-based requests; it does not parse its own serial output. An SDK-independent core owns bounded job policy, registry/cache state and fixture tests. The adapter serializes it with a mutex, persists configuration separately from telemetry, and dispatches only one operation through the BLE worker. HTTP handlers enqueue jobs and return cached state; future timers can use the same store/dispatch path and future publishers can consume validated result snapshots. See the next checkpoint for final implementation and hardware evidence.


### Registry/HTTP increment 0.3.1 implemented and flashed, 2026-11-14

Implemented typed battery discovery/result interfaces and address-based reads in the existing BLE worker while preserving serial scan/read behavior. The protocol query and verified incoming-MTU support are unchanged. monitor_core owns SDK-independent registry/cache/job policy: ten entries, 24 bounded operation records, scan-generation validation, registration only after a valid telemetry sample, refresh deduplication, one delayed retry for connect_failed, retained previous samples on errors, and stable address/type identities. A delayed retry yields to other eligible work. Activity uses a 0.05 A deadband; unknown data remains null/Unknown, and failed reads or samples older than 60 seconds are stale. Browser load requests refresh only for missing/failed or older-than-30-second samples. Positive-current charging and other provisional fields retain explicit verification boundaries.

monitor_service protects the core with a mutex and persists one versioned config blob in batdog_registry, separate from Wi-Fi credentials and transient telemetry. Invalid storage is reported without erasure. Configuration writes must succeed before registry changes become visible; telemetry is not written to flash. UART-loop polling dispatches queued work to the one existing BLE worker, and typed completion callbacks update snapshots after disconnect cleanup. HTTP handlers enqueue/read snapshots instead of waiting for BLE. Future timers can submit through the same policy path, and future MQTT can consume typed validated results without parsing serial or depending on a browser. No unused MQTT/OTA implementation was added.

The ESP-IDF HTTP server serves embedded HTML/CSS/JS and JSON state/details/actions. The plain responsive page provides overview/activity/age/error states, scan/verified add with optional app suffix, rename/remove, asynchronous refresh, per-battery details and recent operation results. Remote names are inserted with textContent rather than HTML. Body size/JSON/label/address/scan-generation validation is bounded. Mutating requests require JSON and a custom same-origin header, with no CORS support; this is a cross-origin form barrier, not monitor authentication. Wi-Fi provisioning/passwords and BMS controls are absent from HTTP. Server sockets bind before DHCP and remain independent of browser presence. Main task stack is 6144, BLE worker 10240, HTTP task 8192 bytes; PSRAM is still not required.

Both native C++ suites passed inside the SDK build. New core fixtures cover five/ten batteries, duplicate refreshes, unknown reboot state, retained cached samples after mixed success/failure, bounded retry/fairness, storage failure, capacity/reservation limits, labels/addresses, and activity. All 51 Python tests and JS syntax check passed. Initial builds caught two integration details: HTTPD_DEFAULT_CONFIG needs explicit httpd_config_t in C++, and this SDK embeds text symbols by basename (_binary_index_html_start etc.). Both were fixed before the successful build. Relevant primary API reference: https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32/api-reference/protocols/esp_http_server.html.

Successful build transcript: build/ttgo-t8/build-ssh-20261114T092546951998Z.log, with adjacent image-info and all-image/source-hash manifest. App is 1138720 bytes, SHA-256 99fb52594207cabc306c89006b2cda5d897c1b63cbc4f1d8a29aab06299abc67; 42% free per 0x1e0000 OTA slot. Native Windows image checksum/hash/target checks and flash-plan validation passed. Flashed COM4 at 460800 baud with all four image hashes verified (flash-phase3-http-20261114T092806943066Z.log); serial smoke/reboot/port reopen passed with the 0.3.1 banner (serial-phase3-http-smoke-20261114.log). Saved Wi-Fi restored and the server reports ready on port 80. Idle empty-registry heap was 93436 bytes, minimum 90756; this does not establish worst-case ten-battery JSON memory or sustained stability. Current hardware summary is validation-phase3-http-20261114.json. No firmware source changed after that build.

Actual HTTP validation is pending. Agent urllib is blocked before connection by WinError 10013, independently of board startup. Added tools/check_http.py so the user can run the same bounded asset/API/error/dedup/responsiveness checks from a normal terminal; it preserves saved batteries and only scans advertisements, with dated evidence. Agent attempt evidence: http-check-20261114T093221264994Z.json. Do not claim API responses passed until actual output arrives. The user was asked to open the page and run this checker; registration/read readiness was requested separately because phone Bluetooth may have been re-enabled.

Added optional tests/web_smoke.mjs using built-in Node 24+ modules and a separate headless Edge profile for empty/five/ten-battery views, text escaping, detail/add/rename/remove/freshness behavior, and mobile overflow/screenshots. It has not passed in this restricted Windows context: browser-level CDP metadata responds but page/renderer startup times out; initial browser diagnostics included GPU child access failures. A non-GPU/in-process-GPU retry did not establish a renderer. No browser/tool sandbox was disabled, personal profile used, or Windows policy changed. Profiles/diagnostics remain ignored under build/web-tests. JS syntax is checked; full browser fixtures, actual Safari/desktop layouts, real registration/rename/remove, registry persistence, cached-error HTTP behavior, and standalone-power acceptance remain required before phase 3 is complete.


### Oversized-request reset correction, firmware 0.3.2, 2026-11-14

The user confirmed that the actual page opens and can scan batteries, without registering any. Their first checker evidence, build/ttgo-t8/http-check-20261114T095613243224Z.json, records matching page/script/styles, available cached state (zero saved batteries), and expected 404/403/415 responses. The next check sends 513 bytes and expects HTTP 413, but the client received WinError 10054. Thus the failure is in rejection/connection handling rather than a failure to serve the page or initiate scanning.

Inspection found that every HTTP error sent a response, set Connection: close, then returned ESP_FAIL, even for handled validation errors. The pinned [SDK URI dispatcher](https://raw.githubusercontent.com/espressif/esp-idf/v5.5.6/components/esp_http_server/src/httpd_uri.c) immediately propagates a failed handler to socket teardown. Normal [request cleanup](https://raw.githubusercontent.com/espressif/esp-idf/v5.5.6/components/esp_http_server/src/httpd_parse.c) consumes remaining body data, but that cleanup is bypassed on failure. Forced teardown with unread body data is consistent with the reported reset hiding the intended error response. The code change addresses that mechanism; a live TCP rerun is still needed before claiming hardware resolution.

The new reject path consumes complete small rejected bodies before replying, with a 128-byte scratch buffer, maximum discard length 4096, and one shared two-second receive deadline across fragments. JSON acceptance stays capped at 512 bytes. Successfully sent normal HTTP errors now return their send result (ESP_OK), preserving normal SDK cleanup rather than forcing a close. Very large, incomplete, or slow bodies explicitly close instead of draining indefinitely; a readable error response is not guaranteed after those forced closes. Accepted-body reading also shares an absolute receive budget. No battery, Wi-Fi, UI, registry, or BLE policy changed.

Added a native test that compiles the actual main/web_server.cpp against SDK I/O seams and the pinned SDK's real cJSON. It verifies 512-byte acceptance, fragmented 513-byte rejection with all bytes consumed and ESP_OK completion, missing/wrong headers, malformed JSON, unknown routes, bounded huge/slow/incomplete requests, no invalid action dispatch, and a subsequent valid request. This is handler/lifecycle regression coverage, not a simulated claim of actual TCP timing. tools/container_build.py runs it with the existing native protocol and monitor policy suites. All three pass.

The Python checker now records each attempt before opening/reading the socket, including case, method, body length, expected status, received status, latency and transport error. Two new host tests reproduce the reset and require a failed result with precise oversized_json evidence; they also verify proper HTTP error replies proceed to scan/dedup checks. All 53 host tests pass. The test was not weakened to accept a reset as equivalent to HTTP 413.

Built/flashed 0.3.2 on COM4. Build transcript: build-ssh-20261114T100333393272Z.log; adjacent image-info and artifact/source-hash manifest preserved. App 1138928 bytes, SHA-256 e28614c634e1adfa8e99562a3c30a632ae63bf0506f58e490c297107f0df84d0; 42% of each OTA slot free. Flash transcript flash-http-reject-20261114T100548419658Z.log contains all four verified image hashes. Serial smoke (serial-http-reject-smoke-20261114.log) passes into the 0.3.2 banner; saved Wi-Fi reconnects at the existing IP, with no disconnect error/retry. No NVS erase or battery read was performed. Current hardware record: validation-http-reject-20261114.json. COM4 is closed and the user has been asked to rerun the checker from their normal terminal; agent LAN sockets remain blocked by WinError 10013. Full registration/read/persistence/browser/standalone acceptance remains pending.


### HTTP checker passes on hardware after 0.3.2 fix, 2026-11-14

The user reran tools/check_http.py successfully. Evidence build/ttgo-t8/http-check-20261114T101035542364Z.json confirms all 30 completed requests matched expected statuses; the 513-byte oversized JSON case now returns HTTP 413 (71.05 ms) rather than the earlier reset. Page/script/styles match the checkout, cached state is available, 404/403/415/400 validation responses are correct, and repeated scans share one active operation. Scan duration was 8363 ms; 17 GET state polls completed during/after the scan, maximum 311.04 ms. Three known battery candidates were found. Snapshot heap readings ranged from 88620 to 91620 bytes; no long-term stability conclusion is drawn from this short run.

The checker started with zero registered batteries, so its details loop did not exercise populated battery detail responses. The user has separately confirmed the page opens and scan UI is responsive; registration/read/details/rename/remove/persistence and actual Safari/standalone flows still need acceptance. Per-device identities and signal snapshots were saved only in ignored .local/batteries.local.txt. The strongest known nearby pack and one currently visible backup were selected for the next user UI check, with their existing app suffixes supplied in the question.

A passive, bounded UART capture was started to observe those web-driven operations without proxying HTTP, requesting BLE work, or rebooting the board. It records only monitor/BLE/sample/status diagnostics into ignored serial-web-registration-20261114T101421387143Z.jsonl, suppressing unrelated raw traffic. Initial BLE state was idle/synced/not faulted. Its 150-second lifetime closes COM4 automatically; coordinate port ownership while it runs. This is the established USB diagnostic channel, not a change to the agent's denied LAN socket access. No firmware changes or additional flash were needed for this validation checkpoint.


### Web registration/details and saved registry reboot verified, 2026-11-14

The user confirmed Both work after the requested page flow: register the two selected known packs with friendly names/app suffixes, try Refresh all, and open each name for details. The bounded UART capture independently observed the two web-driven registration reads, without issuing BLE commands itself. The first succeeded in 1690 ms. The second initially failed connection establishment (1122 ms), then the same monitor job retried automatically once after backoff and succeeded (1540 ms). Both successful links negotiated MTU 131 and returned 105-byte notifications with valid decoded samples. This verifies the new monitor queue retry on real hardware; the failure is retained in the capture instead of hidden. Individual aliases/addresses/readings were appended only to ignored .local/batteries.local.txt. Refresh-all and details UI success are user-reported, not inferred from registration-only capture evidence.

After the passive capture closed COM4, the agent checked BLE idle, requested a software reboot, and observed the valid persisted registry load count (2/10 batteries) before the 0.3.2 ready banner. Saved Wi-Fi reconnected and a serial ping passed. Evidence: build/ttgo-t8/registry-reboot-20261114.json; registration capture: serial-web-registration-20261114T101421387143Z.jsonl. The count/valid registry blob survives software reboot; exact names after restart and physical power/standalone acceptance await the user's view check. No registry/NVS reset, new firmware changes, or additional flash occurred in this validation.

The user added an explicit planning constraint: hold before the M5Stack Pico target phase because a plan change is forthcoming. This is recorded prominently in PLAN.md, RESUME.md, and README. Continue T8 phase-3 work only; do not start Pico wiring/target implementation/flashing/rollout or treat successful T8 validation as permission to advance to that phase.

The next acceptance questions ask for temporary rename/back and remove/re-add, followed by powering the T8 from a USB charger/power bank without PC data and opening the monitor in iPhone Safari to verify saved registrations and refreshing. Neither is yet confirmed. COM4 is closed. Later real final-failure/stale display, larger browser fixtures, and sustained stability remain explicit. No duplicate request for firmware changes or permissions is needed to complete the existing T8 validation scope.


### Management UI and standalone Safari acceptance passed, 2026-11-14

The user replied Both worked well to the requested temporary rename/back, remove/re-add, and subsequent standalone-power Safari checks. This confirms those management actions, retained registrations after physical power loss, and live refreshing in iPhone Safari while the T8 is powered from a USB charger/power bank without PC USB data. They then reconnected the ESP to the PC. No further firmware changes or flash were required.

The agent matched the CP210x bridge by VID/PID and stable USB serial, confirming it is still COM4 after reconnection. A read-only UART check observed saved Wi-Fi configured/connected with no disconnect error or retry, BLE initialized/synced/busy=0/faulted=0, and device status free_heap=92620 / heap_min=87684 bytes. The agent did not request a reboot or BLE operation during this post-return check. COM4 closed normally. Evidence: build/ttgo-t8/standalone-and-management-20261114.json and the updated validation-http-reject-20261114.json. User-supplied acceptance is distinguished from the independently observed post-return diagnostics.

The main T8 monitor/management flows now have real-device user acceptance. Asked the user to run the existing optional Node/Edge fixture harness from their normal terminal to close empty/five/ten-battery browser checks. Improved that test's navigation synchronization so a same-count previous document cannot falsely satisfy a new page wait; also wait for the asynchronous initial freshness request before checking it and preserve full browser exception descriptions. JS syntax passes, but actual browser fixture execution remains pending. These are test-only changes and require no firmware rebuild/flash. Real final-failure/stale rendering and sustained/provisional-field/radio checks remain explicit broader validation gaps. Pico work remains on hold pending the revised plan.


### Browser fixtures passed; validated T8 checkpoint and next-phase hold, 2026-11-14

The user ran node tests/web_smoke.mjs in their normal terminal and supplied a passing Edge 157.0.4341.57 result. The agent read build/web-tests/result.json and inspected desktop-10.png and mobile-10.png. The suite passes empty/five/ten-battery views; cached/unknown/stale/error/activity rendering; remote-name text escaping; details/scan/add/rename/remove/freshness interactions; and mobile overflow checks. No browser runtime exceptions were reported. Desktop shows a readable three-column layout, mobile a single-column layout with accessible controls. The deliberately hostile synthetic name is rendered as literal text, not an image/script. This is synthetic browser evidence, separate from actual iPhone Safari and two-battery hardware tests.

Archived the exact passing JSON and both screenshots under build/web-tests/passed-20261114T103718603715Z/, with file hashes and current harness/web-asset source hashes in manifest.json. The latest-run filenames remain available but future test runs may overwrite them; this archive preserves the checkpoint. The aggregate validation-http-reject-20261114.json links this passing suite to the firmware/hardware evidence. No firmware change, rebuild, flash, additional serial operation, or browser/tool sandbox change occurred during this recording. The normal user terminal remains the route for headless fixture execution; the agent's own renderer restriction is unchanged.

The T8 functional checkpoint now covers the implemented main flows: HTTP validation and scan deduplication, real scan/validated registration/read/refresh/details, management changes, automatic connection retry, saved registry after software restart and physical power loss, and standalone-power operation in iPhone Safari. The native model and browser fixtures establish five/ten-entry policy/UI behavior, not physical ten-pack radio behavior. Real final-failure/stale rendering across BLE/HTTP, sustained reliability, positive charging/current calibration, and provisional field interpretation remain explicit broader verification gaps.

Stop before the M5Stack Pico target phase pending the user's revised plan. There is no current acceptance question pending and no permission to advance automatically to another board or OTA. Firmware remains 0.3.2 on the T8, last confirmed COM4, with serial connections closed. Preserve the user's staged/unstaged Git work; no commit is created by the agent.

## 2026-11-15 - revised roadmap and separate UI development handoff

The user supplied the revised plan requested at the prior checkpoint. Stay on the existing TTGO T8. Next is interactive UI/UX work facilitated by a dependency-free Node.js server, then authenticated OTA, then periodic monitoring. MQTT/Home Assistant integration is a separate open decision; recommending that MQTT wait for an actual consumer does not remove the shared publisher boundary. All hardware selection/ports move to the end. The user now physically owns an M5Stamp C3; a LILYGO T-Display is under consideration for button-triggered quick statistics, exact variant undecided. Stamp Pico becomes optional rather than a required next target. The older planning hold is superseded by this order, not permission to implement hardware or OTA during the UI task.

Created docs/UI_DEV.md as a self-contained brief and ready-to-use prompt for a separate user-led agent. Prefer one tools/dev_server.mjs file with Node built-ins, serving the actual main/web assets from disk on each request. The four synthetic fixtures are Idle 100%, Idle 50%, Discharging 80%, Charging 30%. The user explicitly confirmed an empty saved registry on every server restart, with all four available through scan/add. Browser reload retains in-process state; process restart clears all mutable state. Match the real API/job/freshness behavior without a mock-only production UI branch. The current tests/web_smoke.mjs already supplies useful response shapes, but its immediate-done jobs and single-candidate discovery are not the desired interactive server behavior. No server, UI redesign, firmware feature or hardware change was implemented in this planning revision.

OTA has no identified architectural blocker: dual application slots are reserved and assets are embedded in the app. The next phase must still measure authenticated HTTPS memory alongside BLE/Wi-Fi, finalize password/certificate provisioning/trust/recovery and install a rollback-enabled bootloader/application baseline once through USB. Thereafter routine app/UI updates can travel over Wi-Fi; COM remains for initial setup, network/firmware recovery and low-level debugging. Bounded network diagnostics/version/boot confirmation are planned so removing serial does not remove routine observability. The device's OTA capability does not remove this agent's LAN socket restrictions; user-run uploads may remain necessary. Do not misuse the restricted builder as a proxy. ESP-IDF's inactive-slot and boot-confirmation mechanism is documented in the [pinned-version OTA guide](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32/api-reference/system/ota.html).

Periodic goals confirmed by the user: configurable roughly 5-10-minute background reads, last-check information, tolerance of some unavailable batteries. A five-minute default, 1-60-minute range and Off are proposals pending agreement. Use the existing worker/queue, deduplicate manual/timer work, avoid overlapping/catch-up cycles, continue after bounded failures and keep old samples visibly dated. The present 60-second stale threshold and 30-second on-load freshness gate need deliberate adjustment for periodic mode; otherwise normally scheduled data would appear stale and tabs could trigger unnecessary reads. Separate last attempt/outcome, last success/sample age and next check. Use monotonic relative ages without requiring internet; absolute times need synchronization. Persist settings rather than telemetry.

Recommendation under discussion: periodic monitoring should ship without requiring MQTT. The [Home Assistant RESTful integration](https://www.home-assistant.io/integrations/rest/) can read cached JSON from the existing HTTP API, with stable battery IDs and age/error handling. The [MQTT integration](https://www.home-assistant.io/integrations/mqtt/) offers broker-based push and discovery, useful for multiple consumers and later HA entity setup, but requires additional infrastructure. Neither MQTT alone nor the existing local page provides history/alerts/off-LAN access automatically. If MQTT is chosen, its outage must not block monitoring and gateway availability must remain distinct from individual battery freshness. Topic schema, broker/security configuration and HA discovery remain open.

Updated PLAN, README and RESUME to reflect the revised order and current ownership; historical 0.1/0.2 checkpoints are labeled as historical rather than current firmware. Documentation-only changes: no build, flash, serial command, container lifecycle operation, network reachability claim or new test pass in this revision. Prior firmware/evidence remains 0.3.2. No subagents spawned and no Git commit created.

## 2026-11-15 - Node.js development device implemented; UI work remains separate

The user explicitly requested spawning an agent to implement the dev server only, leaving UI/UX refinement for a separate agent later. Delegated that bounded task to dev_server. Added tools/dev_server.mjs using only Node built-ins, serving the actual unchanged main/web assets per request, with no-store/CSP headers and an explicit asset allowlist. Default invocation is `node tools/dev_server.mjs`, loopback port 8080, with explicit host/port options and clear startup/stop/errors. No npm install, container or device access is involved.

Four synthetic batteries have the requested fixed SOC/activity states. Startup/restart clears registrations, aliases, samples, discoveries and jobs; browser reload and different tabs share the live process state. Scan/add/refresh and management use the existing device's API shapes/statuses and short asynchronous operations through a single worker, with generation checks, pending-job sharing, bounded 24-job history and existing freshness/age policy. Registration becomes visible after its simulated read. Optional --fail-refresh preserves Demo Load's previous sample with a timeout/error on refresh. This opt-in scenario aids later error/stale UI work and is not evidence about real batteries. The simulator reports its firmware identity as dev-simulator; heap/protocol fields are fixtures, not measurements.

Added tests/dev_server_test.mjs, no dependencies, with passing evidence under ignored build/dev-server/result.json. Six grouped checks cover exact production assets/allowlist/cache/CSP, all four samples, asynchronous serialization and deduplication, scan selection, details/freshness, management and atomic invalid rename, 513-byte rejection and malformed inputs, bounded operation history, optional failed-read retention, CLI/cwd/port errors and process restart reset. The root agent reviewed the server and tests, checked syntax/help, and independently ran the existing HTTP checker against the real CLI on a temporary loopback port. That check passed: four discovered candidates and maximum sampled state latency 21.71 ms. Evidence: build/ttgo-t8/http-check-20261115T185835338422Z.json and build/dev-server/http-validation-20261115T185834549518Z.json, with adjacent server/checker logs. The temporary server was stopped. This evidence is for the simulator, not the physical ESP32.

README and UI_DEV now provide actual start/stop/manual check instructions and a later-agent prompt that uses the completed server rather than reimplementing it. PLAN/RESUME distinguish server completion from the still-pending UI refinement. No main/web, firmware, browser harness, build configuration or device state changed; no new browser/iPhone result is claimed. Previous browser fixtures remain the unchanged-assets checkpoint. No Git commit was created. Next action for the user is a manual browser preview; next implementation session is interactive UI work using UI_DEV.md.


## 2026-12-09 - compact UI accepted; authenticated OTA baseline

The user accepted the compact UI on the T8, then authorized authenticated OTA with continued USB support and a host upload command. Firmware 0.4.0 adds a separate one-client HTTPS update/diagnostics service, USB-only identity enrollment/recovery, an inactive-slot streaming updater, rollback startup confirmation and a 15-second main-task watchdog. The ordinary HTTP monitor remains login-free. No periodic monitoring or hardware port was added.

The host helper tools/ota.py enrolls a unique certificate and a password-derived credential over USB with no raw transcript, private-key file or secret argv. It stores only the public certificate pin/salt locally and checks that pin before sending HTTP credentials. The firmware stores its private key and hashed verifier in a separate NVS namespace; physical flash encryption remains outside this scope. HTTPS stays disabled without an identity. Setup rotates the identity; trust export and OTA-only removal support recovery. See OTA.md for the precise protocol, commands and limitations.

All 61 Python host tests and five native suites pass. The actual OTA handlers are compiled against explicit SDK seams to test auth-before-read, bounds/fragmentation, BLE admission exclusion, failed writes/hash/truncation/end validation, initial baseline confirmation and rollback selection. Cryptographic seams in those native control-flow tests are synthetic; separate host TLS tests exercise real certificate pinning/authenticated transfer/boot-result handling against a synthetic server.

The USB baseline and rollback-enabled bootloader were installed without changing the partition table or erasing NVS. Serial smoke passed, saved Wi-Fi reconnected, and four saved batteries loaded. Temporary private USB enrollment started the HTTPS service at roughly 80 KB free heap before any TLS connection; the test identity was removed afterward. No temporary password or private key was saved/logged. Final firmware build/hash/deployment evidence lives in ignored build/ttgo-t8/ota-baseline-final-20261209.json, with dated build/flash/serial logs and ota-enrollment-20261209.json for the enrollment trial.

The user still needs to choose their own password with the interactive setup command and run the first HTTPS upload from their normal terminal. The agent's direct LAN sockets remain blocked; no builder proxy or permission change was used. Actual device TLS handshake/upload, interrupted-update safety, physical rollback and TLS/BLE peak memory remain explicit acceptance work. Do not report the synthetic tests or server-start measurement as those hardware results. USB remains attached and available for that validation and recovery. No commit was created.


## 2026-12-10 - first real HTTPS upload passed; host upload progress

The user supplied the upload helper's successful real-device result: firmware 0.4.0 in ota_1, expected image digest 31c92a8c36104af3194879cdf3f24055c8a8c2bc2db77f55c5b87cdb6ffe2db6, boot_confirmed/configured/https_ready true, free heap 52012, minimum heap 46672, largest free block 51200 bytes, uptime 7754 ms. The helper reported PASS after the new boot confirmation. This is user-supplied evidence, preserved in ignored build/ttgo-t8/ota-user-upload-20261210.json; no independent agent LAN check is claimed. Physical interrupted-update/rollback and concurrent TLS/BLE behavior remain explicit gaps.

At the user's request, tools/ota.py now reports transfer percentage/byte counts plus device-check, image-validation, restart wait and boot-confirmation stages. Interactive terminals update transfer progress in place; redirected output is throttled to roughly ten-percent steps. Five-second waiting updates cover the reboot/confirmation period. Progress uses stderr, preserves the final stdout JSON/PASS, and terminates a partial terminal line on failure. The existing real local TLS test now exercises progress during a multi-chunk upload and verifies that completion is shown after boot confirmation without revealing credentials. A focused test covers interrupted terminal-line cleanup. This is a host-only change; no firmware build, flash or serial/device operation was needed.


## 2026-12-10 - periodic monitoring implemented and deployed

The user approved the proposed periodic scope and authorized implementation: five-minute default, page-configurable 1-60 minutes and Off, standalone timer reads, shared manual/timer queue, retained last-good samples, and last attempt/outcome/success/next-check display. Firmware 0.5.0 implements this on the existing T8. The registry storage schema remains v1; a separate interval_min key in the existing registry namespace stores only the interval. No telemetry is persisted. Identical settings avoid extra writes; storage errors leave the active setting unchanged. Existing older firmware can still read the registry during rollback.

Startup schedules checks after five seconds. Each battery is next due one interval after its completed attempt; manual reads postpone its due time, failed attempts retain data and defer another scheduled attempt to the interval. A due batch must finish before a new one starts, and existing jobs deduplicate timer/manual requests. Off cancels queued scheduled jobs while letting an active or explicitly requested manual read finish. The existing BLE admission flag also suspends scheduling during OTA. There is no catch-up history or second worker.

The API adds POST /api/settings (interval_minutes), state.monitoring/stale_after_ms, per-battery last_check_result/next_check_in_ms and job.scheduled. Cards retain the compact design and add a countdown; details show the last completed attempt/outcome as well as successful sample age. Automatic checks below the cards exposes saved interval/Off controls. Scheduled page loads display cached data without enqueuing reads. Off preserves the previous one-time page-load freshness request; ordinary state polling never starts BLE. Age-based staleness is interval plus a one-minute grace, or the prior 60 seconds when Off. Read failures remain stale immediately, even for a recent sample. All timing is relative/monotonic.

Six native suites and 62 Python host tests pass. New native policy/actual-service tests cover timer timing, queue sharing, cancellation, no catch-up, failed-read retention, invalid/unchanged/failed setting saves, restart reload, unchanged registry storage, OTA reservation and diagnostic fields. The Node simulator now models the same settings/timer behavior and resets its settings at process restart. Its tests use a controlled monotonic clock to prove background scheduling without page polls and failed-pack continuation. Edge fixtures pass the settings and existing management flows, scheduled cached load, Off freshness, mobile overflow and four-card fit at 320x568/390x650/1280x720. The small-phone card bottom spacing was reduced to retain the approved fit while giving the settings summary a 44-pixel target. Default-context rendering timed out; the existing harness ran successfully in an approved normal process without disabling the browser sandbox. Passing screenshots/results/source hashes are archived under build/web-tests/periodic-passed-20261210/.

The verified 1,240,896-byte image was flashed on COM4 with all four hashes verified and no NVS/full erase. Serial smoke passed. During a temporary one-minute hardware trial, Off and the one-minute interval survived restart, all four saved packs returned valid samples, and two packs were observed completing a subsequent timer-driven check. The agent issued only bounded serial status/configuration requests, never HTTP or explicit refresh commands during the timed observation. The final five-minute interval was restored. Wi-Fi reconnected, the saved registry still held four entries, BLE was not faulted, OTA was ready and its certificate/salt matched the existing enrolled host pin. No password or OTA private key was read. Serial sessions closed normally.

Evidence: build/ttgo-t8/periodic-20261210.json aggregates image/build/source identity and checks; periodic-hardware-20261210.json and periodic-events-20261210.jsonl retain indexed timing/status snapshots; serial-periodic-20261210.log and flash-periodic-20261210.log retain serial/flash evidence. This is bounded successful-radio evidence, not a long stability claim or a new physical five/ten-pack test. Failed refresh retention is covered by native/simulator/browser tests; actual final BLE failure through HTTP/UI, mixed-result sustained memory/radio behavior, physical iPhone review of the added controls, and earlier OTA interruption/rollback checks remain open. No new hardware, MQTT or Git commit was added.


## 2026-12-10 - user accepts monitoring after approximately 24 hours

The user reports: "the monitor works and survived 24 hours. All seems ok." Record this as user-reported acceptance of the deployed 0.5.0 monitor and its real UI in normal use. It extends the previous bounded hardware observations with an approximately 24-hour operational report. No raw uptime/heap trace, exact cycle or reset count, specific failure-recovery event, browser identity, fleet-size change or new physical five/ten-pack test was supplied; none is inferred.

Periodic monitoring is now accepted for normal use and the project is ready for the next roadmap discussion: decide whether an MQTT/Home Assistant integration has a concrete consumer/use case, otherwise defer it and discuss hardware selection. Existing candidates remain the owned M5Stamp C3, a possible LILYGO T-Display with the exact variant undecided, and optional Stamp Pico. No integration, board implementation, new firmware or deployment is authorized by this discussion request.

Updated README, PLAN, RESUME and the UI handoff to reflect acceptance and remove stale requests for real UI review/deployment. Longer instrumented mixed-result radio/memory behavior, final failed BLE refresh retention through HTTP/UI, provisional protocol fields, physical five/ten-pack scale, and OTA interruption/failed-startup rollback/concurrent TLS memory checks remain distinct validation gaps. Documentation-only update: no device connection, build, flash, new test execution or Git commit.


## 2026-12-10 - MQTT/HA postponed; analytics discussion next

The user explicitly postpones MQTT/Home Assistant because they have no active installation. They instead want accumulated analytics directly on the device and have several feature requests that need discussion first. No analytics implementation, metrics, retention/persistence policy, storage architecture, time model or UI scope has been agreed. Do not start broker/integration work or analytics coding before that discussion; hardware selection remains later.

Updated README/PLAN and added a concise continuation handoff at the top of RESUME.md, preserving the accepted 0.5.0 monitoring baseline, user-reported 24-hour acceptance, build/deployment constraints and outstanding validation gaps. The next response should hear the feature requests, not repeat setup or move to another board. Documentation-only update; no code, device action, build, test run or Git commit.

## 2026-12-10 - analytics/NTP/mDNS implemented and deployed as 0.6.0

The user completed the discussion and authorized implementation: RAM-only 24-hour SOC chart with ten-minute slots in details, lifetime minimum (first equal occurrence; date when synchronized, relative otherwise), idle-included discharge-session hours/reset on observed charging, and estimates to reported 0%/100% using remaining Ah and up to three same-direction currents. Start estimates with one reading; idle/direction changes/prolonged gaps reset smoothing. Three failed completed checks pause duration at the last successful reading, exclude unknown gaps on recovery, and mark an interruption. NTP defaults to router, mDNS to batdog, both COM-configurable. The user confirmed both 50 Ah and 100 Ah packs are still monitored. No MQTT or board port.

0.6.0 adds bounded portable analytics to the existing store, detail-only bounded-hex history, Canvas rendering, independent asynchronous SNTP/mDNS services, per-identity nominal capacities, tools/settings.py, simulator behavior and tests. No analytics writes to flash; registry v1/Wi-Fi/OTA formats are compatible. Existing app comparisons do not establish the BMS full-capacity field, so nominal fallback remains explicit. The real 50 Ah pack has its saved override; other current packs use 100 Ah. No private identities are hard-coded in tracked sources. A native analytics object measures 232 bytes; ten objects plus nominal doubles total 2400 bytes. mDNS 1.15.1 is pinned with a registry checksum; its interface capacity is two to accommodate the upstream duplicate-interface initializer, while only STA/HTTP is enabled. Final build has no warning from that configuration.

The stopped compiler container was recovered using a narrowly approved existing Start command (the user also confirmed startup), without recreation or persistent access-policy changes. Authenticated build-only SSH worked. Eight native suites, 65 Python tests, eight simulator groups and Edge fixtures pass. Browser cases cover chart gaps, lifetime minima/calendar/relative time, charge/discharge estimates, unknown/error/offline state, and 320/390/1280px detail layouts. The successful build is build-ssh-20261210T213721334011Z; image 1297792 bytes, 34% OTA-slot headroom, SHA-256 d5b02edbb9013071d99176aeed0fc92db168501e14b454c77c4910d029701696. USB flash hashes and generated plan validated; 20 serial pings, malformed-input recovery, reboot and reopen passed.

Hardware retains four battery IDs/names/suffixes, Wi-Fi, certificate pin and the user's saved ten-minute interval. Temporary hostname/public-NTP and nominal-capacity settings survived reboot. Defaults were restored to batdog/router and survived the subsequent smoke reboot. Router NTP did not synchronize during the bounded test; pool.ntp.org did. Existing minimum records acquired calendar timestamps without another BLE read. Router was restored again; this boot retains the successful time anchor, while a restart requires fresh synchronization. No persistent clock/sample history is stored.

Scoped approved direct LAN HTTP/browser checks now work, while the default workspace path remains restricted. Four real refreshes succeeded alongside HTTP details and three pinned TLS handshakes/unauthenticated status rejections, with no reset (monotonic uptime increased). Minimum recorded free heap was 20540 bytes; final free/largest block were 66172/55296 bytes at that checkpoint. This is bounded coexistence evidence, not a sustained leak test or fresh authenticated firmware upload. The actual device page/details/chart rendered in Edge at 390px without overflow/runtime errors. The existing HTTP checker passed assets/limits/scan dedup and responsive polling, maximum observed GET 780.99ms. Images/results/private raw evidence are ignored under build/web-tests and build/ttgo-t8/analytics-*.json; analytics-final.json binds hashes.

The validation runner's source address is in a different private subnet from the device. Neither Windows lookup nor bounded raw multicast/unicast mDNS queries received a reply over this path. The device reports its responder initialized as batdog; same-LAN/iPhone .local resolution remains a user check, not claimed acceptance. User analytics UI review, longer analytics operation, positive-current/numeric-current/remaining/full-capacity app comparisons, physical fleet scale and broader OTA interruption/rollback/authenticated-upload checks remain explicit. The earlier 24-hour report applies to 0.5.0. All serial sessions are closed; no staging or commit.

## 2026-12-11 - UI revision prepared; four favicon choices

The user reports 0.6.0 generally works and continues testing. They suspect router configuration for mDNS/NTP and will investigate; no confirmed network diagnosis or new acceptance duration was supplied. Requested: remove the offline word but keep circle/tooltip, offer two car-battery and two bat-dog favicon concepts, replace the discharge idle parenthesis with question-mark help, and replace card voltage with current then time to full/empty.

Prepared 0.6.1 implements those UI changes. A shared estimate serializer adds only estimate_target/estimate_hours to each overview battery, without history or per-card detail requests. Serial indexed diagnostics strip those additional fields to retain the bounded response. Idle/stale/error/offline estimates are omitted; the client also ages them out. Voltage remains in details/API. Help opens on hover/focus/tap and retains keyboard focus through detail updates. At 320px the card title spacing is slightly tighter, retaining the existing whole-card hit area and four-card/footer fit. No BMS/math/storage policy changed.

Eight native suites, 65 Python tests, eight simulator groups and Edge fixtures pass. New coverage checks overview/detail estimate consistency, unknown/stale values, no card detail requests, numeric order, missing voltage, circle-only offline status with tooltip, help focus and a one-line label at phone sizes. Build log build-ssh-20261211T202733880837Z.log produced a validated 0.6.1 image of 1300480 bytes (34% OTA slot free), SHA-256 8549ad259b151cf0d07fad26e474ae5cc05511bae1eeb2feafcc4c4d1edf3780. Manifest: build/ttgo-t8/ui-061.json. Browser archive: build/web-tests/ui-061-20261211/.

The built-in imagegen tool generated four distinct transparent PNG candidates, saved under docs/design/favicon-options/ with exact prompts, a local HTML comparison and preview.png showing enlarged and actual 16/32px light/dark samples. Labels: A1 classic car battery, A2 angled car battery, B1 winged puppy, B2 upside-down bat-dog. These are design sources, not production-sized firmware assets. Await selection before packaging/wiring the actual favicon.

The session's project-only builder key was reauthorized through the existing scoped wrapper and the normal restricted SSH build passed. The device was not connected, reset or flashed this turn, preserving the ongoing 0.6.0 RAM-history test. No production favicon has been selected, no hardware UI acceptance is inferred, and no files were staged or committed.

## 2026-12-11 - B1 selected; OTA update authorized

The user chose to keep A2 and B1, using B1 as the current favicon. Only those two originals remain under docs/design/favicon-options/, with updated comparison/prompt records; discarded project copies were moved to ignored build storage, leaving the original generator outputs untouched. tools/package-favicon.ps1 packages B1 without changing the design source, using Windows System.Drawing to produce transparent 16/32/48px PNG frames in a 6771-byte ICO. Firmware embeds that binary and serves /favicon.ico with an explicit byte count and image/vnd.microsoft.icon MIME type; the page links it and the simulator serves the same file. No runtime resizing or large source PNG is embedded.

Actual native HTTP-handler tests cover embedded NUL bytes and MIME, the simulator compares exact icon bytes, and Edge decodes the icon alongside the existing UI fixtures. Eight native suites, all 65 Python tests, eight simulator groups and browser fixtures pass. The existing HTTP checker now checks the binary favicon as well as text assets. Final build build-ssh-20261211T203748823532Z.log produces 0.6.1, 1307472 bytes, 33% slot headroom; file SHA-256 da2a4992e3102fc05236c9c9b10a7ca758d42aa1a037e628c861c1506e22a59d, image digest c26d314876af1035abe129e3f8dc0328dffad195255d23ccad6d0cbf91d4d890. The final UI/favicon manifest is build/ttgo-t8/ui-061.json and browser results are archived under build/web-tests/ui-061-favicon-20261211/.

The user then said the device is no longer attached over COM and explicitly requested OTA. Ordinary HTTP confirmed the old 0.6.0 image was reachable, retaining four batteries and the ten-minute interval. The prepared image and pin are ready; the agent does not hold the administrator password or bearer token, so the user was given the existing upload command and asked to enter the password only at its local hidden prompt. The helper verifies image/digest/boot confirmation. Deployment remains pending that authenticated step; do not infer success from image preparation. No USB operation, secret-in-chat request, staging or commit.


## 2026-12-11 - user confirms OTA/UI and router fixes; locale question

The user reports the OTA update works and says router configuration changes appear to have fixed NTP and mDNS. Record this as user-reported success, separate from the earlier routed-runner discovery limitation and previous measured USB checkpoint. No further upload/password request is needed; the device remains disconnected from COM. A read-only post-update HTTP check was attempted; its independent outcome is recorded in the current handoff.

The user reports a US-style minimum-SOC timestamp. Inspection confirms app.js calls new Date(minimum_unix_ms).toLocaleString() without locale/options, following the browser runtime default locale/timezone. No explicit US format is set; NTP supplies the clock reference, not regional formatting. Suggested diagnostic is Intl.DateTimeFormat().resolvedOptions() in that browser. No locale preference has been chosen and no firmware/UI code changed for this question.

The subsequent read-only post-OTA HTTP check passes: firmware 0.6.1, exact embedded assets and binary B1 favicon/MIME, retained four IDs/names/suffixes and ten-minute interval, overview estimates without history. Evidence: build/ttgo-t8/ui-061-ota-http.json. Router NTP/mDNS remain user-reported success; no additional device configuration or secret handling was needed.

## 2026-12-11 - power and detail-current colors prepared as 0.6.2

The user resolved the browser locale issue and requested power in battery details plus green/red current for charging/discharging. The UI derives signed watts from the same cached voltage/current reading, shows one decimal, treats missing input as Unknown and avoids negative zero. Fresh Charging current uses the existing green text color, fresh Discharging uses the existing red color; idle/stale/offline stays neutral. Browser-side arithmetic adds no MCU history, API fields or persistence. Existing sampling/deadband/estimate logic, card styling, favicon and date formatting remain unchanged.

Eight native suites and updated Edge fixtures pass; new browser cases cover positive/negative/zero/missing watts and light/dark/idle/stale/offline color behavior. Build build-ssh-20261211T211121497933Z.log produced a validated 0.6.2 image, 1308640 bytes with 33% slot headroom, SHA-256 724618123b5d594a53b9eebe3b1dbd1bf3300dc38dc6c44e8a5d26e0536ca657. Image/source/check evidence is in build/ttgo-t8/ui-062.json and build/web-tests/ui-062-20261211/. No USB/reboot/upload, new dependency or Git staging/commit. The authenticated local OTA helper is the pending deployment step; 0.6.1 remains installed until confirmed.

## 2026-12-15 - HTTP resource validation

The [native HTTP resource test](../tests/http_resources_test.cpp) used the real monitor and web handlers with pinned cJSON, simulated BLE, time, NVS and HTTP I/O. The full case used ten sampled batteries, 24 failed refreshes with retries, 32 candidates and maximum-length names containing quotes or backslashes. On 0.6.3, deliberately failing the second allocation yielded HTTP 200 with the firmware field missing.

| Response | JSON bytes in both builds | Peak live bytes, 0.6.3 → 0.6.4 | Largest request, bytes | Allocation calls | Mean host time, µs |
| --- | ---: | ---: | ---: | ---: | ---: |
| Empty state | 319 | 2,263 → 1,024 | 520 → 1,024 | 42 → 1 | 3.7 → 1.5 |
| Full state | 19,934 | 116,364 → 21,504 | 37,322 → 1,024 | 1,668 → 21 | 165.9 → 74.6 |
| One detail | 1,675 | 8,841 → 2,048 | 2,228 → 1,024 | 123 → 2 | 16.0 → 8.6 |

Both runs tracked requested bytes using cJSON allocation hooks on the builder host. Custom hooks disable in-place reallocation, so the baseline includes overlapping print buffers. Pointer sizes differ on the T8. Counts exclude allocator overhead, HTTP transport, BLE, TLS and stacks. The timing column averages 100 requests with the default allocator and simulated sends. This fixture measures a demanding input, with no claim of a hard upper bound or physical heap savings.

The 0.6.4 test failed each response allocation in turn for full state and detail. It checked cleanup before HTTP 503, failures at each chunk including the final send, recovery on the next request and no queued work if an acknowledgement could not be allocated. A virtual 72-hour exercise polled state 4,320 times during 11,170 read attempts. Three of ten packs were unavailable for 71 hours. The test observed 2,550 terminal failures, retained samples, continued reads for the other packs, recovery in the last hour and no extra storage writes. Node and Edge fixtures covered prolonged failure and the transition through retry, final failure and recovery.

Local ESP-IDF v5.5.6 logs under `build/ttgo-t8/` were `build-ssh-20261215T082152126288Z.log` for the baseline and `build-ssh-20261215T083019378596Z.log` for 0.6.4. The validated application was 1,313,088 bytes with 33% of the slot free. Its image digest was `0a99ac123bbbffdadf45c6d3943088bda1851bc5de77c7ccce9243e05ece2a38`.

## 2026-12-15 - Four-pack hardware run

The user supplied `build/ttgo-t8/soak-20261215T165424766852Z.jsonl` from the [read-only recorder](DEVELOPMENT.md#read-only-hardware-run). All 147 successful authenticated status responses reported firmware 0.6.4, a confirmed boot and the local image digest above. The file covers 150 paired polls at two-second intervals from 16:54:24 to 16:59:22 UTC. Both uptime series advanced throughout their observations.

| Measurement | Observed |
| --- | --- |
| HTTP state | 150/150 successful, 179 ms median, 325 ms p95, 484 ms maximum |
| HTTPS status | 147/150 successful, 1,265 ms median, 1,503 ms p95, 1,855 ms maximum for successful requests |
| Coverage | Four batteries, 4–12 operations, 0–4 candidates, 17 BLE-busy observations. All four last checks were good throughout. |
| State response | 2,660–4,313 bytes, 39,972 µs maximum build time, zero reported build failures |
| Minimum free heap | 9,736 bytes since boot. With a state response buffered, the lowest free heap was 22,340 bytes and the lowest largest block was 17,408 bytes. |
| Minimum unused task stack | Main 2,216 bytes, HTTP 4,588, HTTPS 5,128, BLE worker 5,304 |

Polls 148–150 recorded two `ConnectionResetError` exceptions followed by `SSLEOFError` on HTTPS. They took 62–109 ms. HTTP remained available and reported BLE idle with increasing uptime. The heap minimum first reached 9,736 bytes at poll 115 during BLE activity. Another 32 HTTPS requests then succeeded. The recording ends before any HTTPS recovery could be observed. It cannot establish the failure cause, full-capacity headroom or retention during a battery outage.

The user reported refreshing all batteries near the end, no second OTA client and a successful standalone status check afterward without a restart. The last sampled BLE activity was at 16:58:12 UTC. The operation count stayed at 12 through the first HTTPS failure 66 seconds later and the end of the run. The recorder did not capture individual button presses or the exact stage of the failed connections.

## 2026-12-15 - Dashboard reloads and battery recovery

The user supplied `build/ttgo-t8/soak-20261215T192649360285Z.jsonl` from a 15-minute run with a two-second interval. The recorder started 447 paired polls. Three HTTPS requests took over two seconds, so the recorder skipped the next scheduled start each time. All 445 successful status responses confirmed the local 0.6.4 image. All 446 successful state responses contained four batteries, a full 24-operation history and four candidates. No restart, BLE fault or failed state build was observed.

| Elapsed | Observation |
| --- | --- |
| 0:00–5:00 | All 150 pairs in the opening five minutes succeeded. |
| 5:22–5:26 | During the reported page reloads, HTTPS returned a connection reset and an unexpected TLS EOF. On the next poll HTTPS succeeded and HTTP reset. Neither successful HTTP sample in this group reported BLE busy. |
| 5:28 onward | All 284 remaining pairs succeeded, including those during manual reads and discovery. |
| 6:42–7:04 and 10:16–10:48 | One failed last check appeared in 12 and 17 consecutive observations respectively. All 29 retained the previous charge, current and voltage, marked the reading stale and hid the estimate. All four checks showed success again at 7:06 and 10:50. |
| 10:18 | Minimum heap since boot fell to 5,376 bytes during BLE activity. Both requests succeeded. The minimum before and after the earlier connection failures was 9,312 bytes. |

The user reported recovery after an individual refresh in the second error window. The aggregate record cannot identify the battery, determine the read error or count distinct failed attempts. The user also recalled page reloads during the first run. Neither file includes browser request timestamps or server-side connection errors.

The lowest free heap with a state response buffered was 19,612 bytes. The smallest observed largest free block at that point in response handling was 10,240 bytes. Minimum unused stack was 2,216 bytes for main, 4,540 for HTTP, 5,112 for HTTPS and 5,160 for the BLE worker. Median free heap during HTTPS status was 39,142 bytes in the first five minutes and 39,508 in the last four.

The generated configuration sets `CONFIG_LWIP_MAX_SOCKETS=10`. Each [ESP-IDF 5.5.6 HTTP server](https://github.com/espressif/esp-idf/blob/v5.5.6/components/esp_http_server/src/httpd_main.c#L454-L474) uses three sockets internally. The [HTTPS service starts a separate instance](https://github.com/espressif/esp-idf/blob/v5.5.6/components/esp_https_server/src/https_server.c#L365-L405). This leaves at most four client sockets shared between services. Batdog allows [five HTTP clients](../main/web_server.cpp) and [one HTTPS client](../main/ota_service.cpp). Reloading the uncached dashboard while both recorder connections are open could exhaust the shared pool. Confirm with device logs before attributing the failures to socket exhaustion.

## 2026-12-15 - USB heap comparison on 0.6.4

The [USB recorder](DEVELOPMENT.md#usb-heap-measurements) sampled the T8 every 500 ms in one session. The local file is `build/ttgo-t8/heap-20261215T204119222217Z.jsonl`. The board had about 292 seconds of uptime, four registered batteries and a five-minute interval at the start. The user reported that one pack was distant. Three packs had samples and one had a failed check with no previous sample. The recording omits battery identities.

| Workload, UTC start | USB samples | Lowest sampled free bytes | Median free bytes | Minimum since boot at end |
| --- | ---: | ---: | ---: | ---: |
| 20:41:19 Scheduled checks, dashboard closed | 154 | 64,336 | 65,832 | 39,512 |
| 20:43:12 Dashboard and details | 149 | 62,828 | 65,840 | 39,512 |
| 20:44:27 Two refreshes of all batteries and one scan | 196 | 60,196 | 65,564 | 39,512 |
| 20:47:13 TLS connections alone | 58 | 35,948 | 39,612 | 32,908 |
| 20:47:52 TLS connections paired with HTTP state | 58 | 22,696 | 39,622 | 17,552 |

These are selected request windows, with gaps between tests. The scheduled cycle had three successful reads, one on retry, and one check that failed both connection attempts. Edge opened the deployed dashboard in a disposable profile. It observed 84 successful responses and no browser errors. The first manual refresh succeeded for three packs and the second for two. Discovery returned three candidates. All three previously sampled packs still had readings at browser close. The status minimum stayed at 39,512 bytes through the BLE work.

Each TLS control opened 15 fresh connections at two-second intervals, verified the enrolled certificate and closed the socket 250 ms after the handshake. Neither control sent an HTTPS request or triggered the OTA image check. The second also requested HTTP `/api/state` concurrently. No monitor operations were logged during either control. Free heap returned to 66,172 bytes between tests. Overlapping network traffic alone can substantially lower the minimum. The controls do not identify the allocation behind the earlier 5,376-byte result.

During the following automatic cycle, three refreshes succeeded on the first attempt and one failed both ten-second connection attempts. All USB samples during that cycle showed 66,172 free bytes. Sampling can miss short-lived allocations.

The 13-minute run ended with 66,596 free bytes. Uptime increased across all 1,559 samples. Eight new minima were recorded, all in the TLS controls. Separate USB monitor checks at the beginning and end reported no BLE fault.

## 2026-12-15 - Authenticated status and paired polling

The user supplied two [recorder](DEVELOPMENT.md#read-only-hardware-run) files from the T8 at two-second intervals. All 104 authenticated responses confirmed the expected 0.6.4 image. Uptime was consistent with the earlier USB session. USB recording had ended before these tests.

| Measurement | HTTPS only, 90 s | HTTP and HTTPS together, 120 s |
| --- | ---: | ---: |
| Successful HTTPS requests | 45/45 | 59/59 |
| Successful HTTP requests | None sent | 59/59 |
| Median HTTPS latency | 1,317 ms | 1,312 ms |
| Median free heap during HTTPS status | 39,924 B | 39,920 B |
| Smallest largest free block during HTTPS status | 34,816 B | 27,648 B |
| Minimum heap since boot, first → last status | 17,552 → 17,552 B | 15,748 → 15,212 B |

In `build/ttgo-t8/soak-20261215T210116790539Z.jsonl`, the minimum carried over from the USB controls. HTTPS status alone produced no new low. This leaves the minimum for that workload alone unknown.

In `build/ttgo-t8/soak-20261215T210255401249Z.jsonl`, the first pair already showed a lower minimum. It fell again at poll 25, 50 seconds into the run, and held through the end. A 2,165 ms HTTPS request at poll 5 caused the recorder to skip one scheduled start. Median HTTP latency was 207 ms. The lowest reported free heap with a completed state response buffered was 29,740 bytes. There were no observed resets or state build failures.

All 59 state samples showed four packs, 24 operations and three candidates. Three last checks were successful and one had failed without a cached reading. No sample showed BLE busy or faulted. HTTPS-only polling has no BLE observations. These recordings do not establish behavior during simultaneous BLE work, identify the failed pack or reproduce the earlier 5,376-byte minimum.

## 2026-12-18 - Automatic monitoring on 0.6.4

The user supplied `build/ttgo-t8/soak-20261216T222111451616Z.jsonl`. The planned 72-hour run stopped after 46 h 19 min and 5,556 paired polls at 30-second intervals. All 5,531 successful HTTPS responses confirmed the expected 0.6.4 image. Uptime never decreased in the observations. No state build failures were reported.

Before the incident, 18 periods of single-pack read errors ended in recovery. At 18:40:51 UTC on December 18, all four last checks were successful. At 18:41:21 UTC (20:41:21 Kyiv time), uptime was 69 h 11 min, `ble_faulted` was true and all four checks had failed. All 231 successful HTTP polls from that point retained the four previous readings with the fault still present. Of the entire run, 36 pairs had a transport error on at least one endpoint, including connection resets on both endpoints for the last nine pairs.

The user reported only automatic checks around the transition. That points to the read worker's connection cleanup path. The recorder at the time saved counts without operation errors or the failing cleanup stage, so the exact trigger is unknown. The lifetime heap minimum first reached 2,136 bytes at 08:46:22 UTC during BLE activity. Across the fault transition the minimum was unchanged, free heap in HTTPS status went from 39,408 to 39,404 bytes and the largest block stayed at 34,816 bytes. These samples cannot establish whether a transient allocation failed.

## 2026-12-18 - BLE recovery tests on 0.6.5

A simulated host removed its connection before delivering the disconnect callback. The 0.6.4 worker incorrectly latched a fault in this test. The new worker checks the host connection table, waits for in-progress termination and retries a rejected termination once. It tracks pending connection results across cancellation. A later request can clear a fault only after synchronization and confirmation that the old work has ended.

Native tests covered delayed and missing callbacks, handle reuse, early peer disconnect, host reset, a successful connection racing cancellation, blocked requests and recovery. The dashboard fixture checked the warning and subsequent recovery. The recorder tests covered operation errors, successful retries, privacy and deduplication.

Ten native suites, 82 Python tests, the Node simulator tests and the Edge smoke test passed. ESP-IDF v5.5.6 built a 1,314,176-byte application with 33% of the slot free. The image digest was `e7666b6638ad686bbded5843db046ac5646596ba6dd5db1339e7cbef3b64e331`. The 72-hour native exercise used simulated time. This build has no T8 deployment or hardware recovery result yet.

## 2026-12-18 - Dashboard changes before deploying 0.6.5

The second 0.6.5 build includes signed power below the chart and a confirmed restart under Settings. Its image digest is `7f75529736c17ecdf95f188a838a8262de3dcb5565cedff3c9e9872fbd3469a4`. The 1,316,112-byte application has 33% of the slot free. All four embedded dashboard assets matched the checkout. Regenerating the favicon from the relocated design source produced an identical icon.

Ten native suites and 82 Python tests passed. Simulated HTTP and OTA tests covered confirmation, allocation failure, busy and faulted BLE states, unconfirmed boots, exclusion during uploads and delayed restart. The Node simulator retained registrations and settings across a dashboard restart and cleared readings and history. Edge checked cancellation, duplicate clicks, reconnection and power colors in both themes. No physical restart or T8 deployment was performed.

## 2026-12-21 - Four-pack monitoring on 0.6.5

The user supplied `build/ttgo-t8/soak-20261218T213043846960Z.jsonl` from the [read-only recorder](DEVELOPMENT.md#read-only-hardware-run). The 72-hour run covered 8,633 paired polls from December 18 at 21:30:43 to December 21 at 21:30:14 UTC. Starts were 30.01–30.04 seconds apart. All 8,632 successful authenticated responses showed a confirmed boot and the [second 0.6.5 image](#2026-12-18---dashboard-changes-before-deploying-065). Both uptime series increased throughout. Final uptime was 72 h 3 min.

### BLE and retained readings

All 8,630 HTTP snapshots showed four registered batteries. None reported a current BLE fault or a retained cleanup error. The run passed the 69 h 11 min uptime at which the [0.6.4 fault](#2026-12-18---automatic-monitoring-on-064) first appeared. This verifies continued operation in this run. Recovery from an actual cleanup fault remains tested only in simulation.

The recorder captured 401 distinct refresh operations with a first-attempt `connect_failed`. Of these, 323 succeeded on retry (80.5%) and 78 failed twice. There were 72 separate periods with at least one failed last check. All ended with four successful last checks, within about ten minutes of the first observed error in each period. All 777 failed pack observations across 750 snapshots matched their previous sample timestamp and summary values. No cached samples disappeared or changed. The recording omits pack identities and successful first attempts.

In the first 5,316 polls of each run, failed last checks accounted for 453 of 21,260 pack observations (2.13%) on 0.6.5 and 180 of 21,192 (0.85%) on 0.6.4. These are repeated observations of the latest results. They do not measure the failure probability of individual reads or establish a firmware effect.

### Transport and resource measurements

Both requests succeeded in 8,629 pairs (99.95%). Three HTTP requests and one HTTPS request reported `ConnectionResetError`, with the other endpoint responding each time. These account for all four failed polls. Successful requests had median and 95th percentile latencies of 203 and 284 ms for HTTP, and 1,276 and 1,402 ms for HTTPS. No state build failed. The longest reported state build took 42,098 µs.

The lifetime heap minimum reached 8,956 bytes on December 19 at 18:17:44 UTC and held for the remaining 51 hours. HTTP reported BLE busy on that poll and the previous drop to 9,960 bytes. The corresponding HTTPS readings already showed about 39,500 bytes free. The samples cannot identify the allocation responsible. With a state response buffered, minimum free heap was 22,952 bytes and the minimum largest block was 12,288 bytes. Minimum unused stack was 2,040 bytes for main, 5,104 for BLE, 4,656 for HTTP and 4,876 for HTTPS.

Daily medians in bytes for successful pairs with 24 operations and BLE idle at the HTTP snapshot showed no sustained decline.

| Elapsed hours | Pairs | HTTP free heap | HTTPS free heap | HTTPS largest block |
| --- | ---: | ---: | ---: | ---: |
| 0–24 | 2,772 | 60,416 | 39,536 | 34,816 |
| 24–48 | 2,814 | 60,536 | 39,908 | 34,816 |
| 48–72 | 2,804 | 60,468 | 39,880 | 34,816 |

## 2026-12-22 - Phase 3.1 development checks

The [local checks](DEVELOPMENT.md#local-development-checks) passed with Python 3.14.7, Node.js 24.21.0, Edge and the SSH builder. All 84 Python tests, the simulator, browser fixtures and ten native suites passed. A fresh temporary Windows copy also passed the host checks with the locked npm packages. The native runner passed independently in the pinned ESP-IDF image.

The full HTTP fixture still used 21,504 peak tracked bytes, with a largest allocation of 1,024 bytes. The 72-hour native exercise used a virtual clock. The local T8 build kept version 0.6.5 and produced a 1,317,184-byte image, 1,072 bytes larger than the [deployed dashboard build](#2026-12-18---dashboard-changes-before-deploying-065). All four embedded assets matched the checkout. The local image digest was `0582c11fc346d7f369aa6f930f07322461a6f38cf160b2edf6dcbd883deb30e2`. No upload, flash or hardware test was performed.

The portable monitor and decoder passed clang-tidy in a disposable Linux container. The [workflow](../.github/workflows/ci.yml) passed local actionlint validation.

### Hosted Windows path failure and CI split

The first hosted Windows job failed one of 84 Python tests before reaching the simulator. The flash argument test expected a short Windows directory alias while the tool returned the resolved path. Running the six flash argument tests locally with a real 8.3 temporary directory alias reproduced that failure. All six passed after resolving the expected path. Production path validation was unchanged.

The [revised workflow](DEVELOPMENT.md#continuous-integration) passed actionlint. In a clean temporary Linux copy with Python 3.14.11 and Node.js 24.21.0, formatting, lint, the simulator and clang-tidy passed. Python passed 80 tests and skipped four Windows-specific cases. On Windows, all 26 compatibility tests passed with third-party Python packages disabled. The full local host checks also passed with all 84 Python tests and the simulator.

GitHub Actions run `51108704926` on `4486169` passed all three jobs. Linux ran the host checks, simulator and static analysis, plus the native suites and T8 build. Windows ran the compatibility checks. No device was involved.

## 2026-12-22 - Phase 3.3 typed internal results

The [local checks](DEVELOPMENT.md#local-development-checks) passed before and after the [result handling changes](ARCHITECTURE.md#where-errors-are-handled). Python coverage increased from 84 to 86 tests. Formatting, lint, the Node simulator, headless Edge, all ten native suites and the ESP-IDF 5.5.6 T8 build passed. The portable monitor core and decoder also passed clang-tidy in a disposable Linux container.

The fixtures checked busy deferral and attempt counts, retry timing and history, cleanup overriding connection failure, failed registry and settings writes, serial output and all 24 [dashboard error identifiers](API.md#failures-and-recovery). The simulated 72-hour run completed 4,320 polls and 11,170 attempts. The full state fixture stayed at 21,504 peak tracked bytes with a largest allocation of 1,024 bytes.

The local 0.6.5 image grew from 1,317,184 bytes at `bb4aa31` to 1,317,696 bytes (+512), leaving 33% of the slot free. The client validated the local image with digest `3cd38f882894f88a4a09035a0224d1c97c7479ef6b81ad423587adaf7f45bee6`. All four embedded dashboard assets matched the checkout. No hosted CI run, upload, flash, device restart or hardware test was performed for this increment.

## 2026-12-22 - Phase 3.4.1 monitor persistence

Before moving NVS access out of the service, the ten native suites passed with [synthetic version 1 bytes](../tests/monitor_registry_fixture.hpp) and simulated storage failures. Both the host compiler and the ESP32 compiler accepted the 1,140-byte registry layout and field offsets. The pre-extraction T8 build matched the 1,317,696-byte image size at `706a9fd`.

After extraction, [local verification](DEVELOPMENT.md#local-development-checks) passed with formatting, lint, 86 Python tests, the Node simulator, headless Edge, ten native suites and the ESP-IDF 5.5.6 build. Clang-tidy also passed on the portable core, decoder and [storage adapter](../main/monitor_storage.cpp) with simulated SDK declarations. The NVS fixture checks namespaces, keys, access modes, blob versus integer storage, repair writes and failure handling. A simulated commit failure left the live registry, warnings and queued checks intact. This verifies publication in RAM only. Physical flash behavior after a failed commit remains untested.

The virtual 72-hour exercise completed 4,320 polls and 11,170 attempts with 2,550 terminal failures. Full state remained 19,934 bytes with 21,504 peak tracked bytes and a largest allocation of 1,024 bytes. The linker map still reports 14,120 bytes for the monitor store.

The local 0.6.5 application grew by 144 bytes to 1,317,840 bytes, leaving 33% of the slot free. The OTA client validated the image offline with digest `2bf2d2809dc2b3feee26e360211c3fd795806fbfb222f0246f5ac3fa7246b49a`. All four embedded assets matched the checkout. No hosted CI run, deployment, device restart or hardware test was performed for this increment.

## 2026-12-22 - Phase 3.4.2 monitor operations

The [HTTP fixtures](../tests/http_resources_test.cpp) exercised error precedence and acknowledgement allocation before and after moving POST handling into the [HTTP server](../main/web_server.cpp). Simulated allocation failures on all seven monitor actions returned HTTP 503 with unchanged state and no storage writes. The fixtures also checked deferred registration, label limits, suffix clearing, settings validation, filtered batches and shared refresh IDs. The HTTP resource suite passed with AddressSanitizer and UndefinedBehaviorSanitizer in the disposable Linux builder.

[Local verification](DEVELOPMENT.md#local-development-checks) passed with formatting, lint, 86 Python tests, the Node simulator, headless Edge, ten native suites and the ESP-IDF 5.5.6 T8 build. Clang-tidy passed on the portable core and decoder, plus the service and HTTP server with SDK stubs. The virtual 72-hour exercise completed 4,320 polls and 11,170 attempts with 2,550 terminal failures. Full state remained 19,934 bytes with 21,504 peak tracked bytes and a largest allocation of 1,024 bytes. The monitor store stayed at 14,120 bytes in the linker map.

The local 0.6.5 image grew from 1,317,840 bytes at `3528882` to 1,318,144 bytes (+304), leaving 33% of the slot free. The OTA client validated the image offline with digest `a68233eab920254ff63408a6ecc475d292d56591f4ea142b6f3ef834e44cdcd4`. All four embedded assets matched the checkout. No hosted CI run, deployment, device restart or hardware test was performed for this increment.

## 2026-12-22 - Phase 3.4.3 monitor serialization

Before extracting the [JSON serializer](../main/monitor_json.cpp), the native suites passed new cases for analytics expiration between scheduler ticks and the two serial reports. After extraction, an independent comparison produced the same digest for 42 synthetic outputs from the old and new code. The temporary harness collected state, details and USB reports with a fixed clock for an empty registry, a full registry, a long gap and a reload.

[HTTP tests](../tests/http_resources_test.cpp) covered the exact gap limit, expiration one millisecond later, per-battery versus whole-registry updates, allocation failures and unlocked sends. [Serial tests](../tests/monitor_service_test.cpp) covered field selection, capacity warnings and both allocation-failure messages. The HTTP resource suite passed with AddressSanitizer and UndefinedBehaviorSanitizer. Clang-tidy passed on the portable core and decoder, plus the serializer, monitor service and HTTP server with SDK stubs.

[Local verification](DEVELOPMENT.md#local-development-checks) passed with formatting, lint, 86 Python tests, the Node simulator, headless Edge, ten native suites and the ESP-IDF 5.5.6 T8 build. The virtual 72-hour exercise completed 4,320 polls and 11,170 attempts with 2,550 terminal failures. Full state remained 19,934 bytes with 21,504 peak tracked bytes and a largest allocation of 1,024 bytes. The monitor store stayed at 14,120 bytes in the linker map.

The local 0.6.5 image shrank from 1,318,144 bytes at `2f0aa7e` to 1,318,096 bytes (−48), leaving 33% of the slot free. The OTA client validated the image offline with digest `25236eb7184d599e2e645bca10bd666be0ca1d3d4eef361a829e36a2a4d4686d`. All four embedded assets matched the checkout. No hosted CI run, deployment, device restart or hardware test was performed for this increment.

## 2026-12-22 - Phase 3.4.4 per-battery runtime state

The native suites passed before and after grouping [runtime data](ARCHITECTURE.md#what-survives-a-restart). The [core tests](../tests/monitor_core_test.cpp) exercised failed and successful removal at the first, middle and last positions, slot reuse in a later history bucket and a shift during a scheduled batch with a running read, a queued read and a retry. The [service tests](../tests/monitor_service_test.cpp) restored a saved capacity on re-registration beside a pack with a capacity warning. The version 1 registry layout and byte fixtures passed unchanged apart from runtime field access.

An ESP32 compiler probe measured a 200-byte cache, 232 bytes of analytics and an 8-byte capacity. The 440-byte record added no padding. The linker map still showed a 14,120-byte store. A standalone compile with `-Os -fstack-usage` estimated 1,184 bytes for initialization in both versions, 1,424 then 1,184 for removal and 1,232 then 1,216 for completion. These are individual function frames. Device stack headroom was not measured.

[Local verification](DEVELOPMENT.md#local-development-checks) passed with formatting, lint, 86 Python tests, the Node simulator, headless Edge, ten native suites and the ESP-IDF 5.5.6 T8 build. Clang-tidy passed. The core, service and HTTP suites passed with AddressSanitizer and UndefinedBehaviorSanitizer. The 42 synthetic HTTP and USB outputs matched the 3.4.3 digest. The virtual 72-hour run completed 4,320 polls and 11,170 attempts with 2,550 terminal failures. Full state remained 19,934 bytes with 21,504 peak tracked bytes and a largest allocation of 1,024 bytes.

The local 0.6.5 image shrank from 1,318,096 bytes at `34ed9a5` to 1,318,000 bytes (−96), leaving 33% of the slot free. The OTA client validated the image offline with digest `b1e030dc69cf9d11ad36dd39c615cd78054703f7f4056783fcee7c70dcca0641`. All four embedded assets matched the checkout. No hosted CI run, deployment, device restart or hardware test was performed for this increment.

## 2026-12-22 - Phase 3.4.5 monitor lock scope

The [earlier T8 recording](#transport-and-resource-measurements) reported no failed state builds and a maximum build time of 42,098 µs. The [timer](../main/web_server.cpp) includes mutex acquisition and JSON construction. It cannot isolate lock contention. Serialization still runs under the monitor mutex to keep readings, analytics expiration and job status coherent without copying the store. Registry and settings writes still share the lock with publication in RAM.

A temporary host probe wrapped the USB capacity command's output calls. All four replies printed under the mock lock before the change and all four printed after release with the change. The replies matched for a successful save, an invalid value, an unknown identity with malformed input and a failed save. The [serial regression tests](../tests/monitor_service_test.cpp) also check validation precedence. This verifies lock scope in a single-threaded fixture. It does not measure device latency.

The [full local checks](DEVELOPMENT.md#local-development-checks) passed again, including 86 Python tests, the simulator, Edge, ten native suites and the T8 build. Clang-tidy and both sanitizers passed on the monitor service. The virtual 72-hour counts, HTTP memory measurements and 14,120-byte store matched 3.4.4.

The local 0.6.5 image remained 1,318,000 bytes with 33% of the application slot free. The OTA client validated it offline with digest `486d994aff39f1805247571b820d68280fead4b1a1713854a481638e44828804`. All four embedded assets matched the checkout. No hosted CI run, deployment, device restart or hardware test was performed for this increment.

## 2026-12-22 - Phase 3.5.1 browser request fixtures

Two runs of the [Edge suite](UI_DEV.md#check-a-change) reproduced both issues with the unchanged dashboard from `da9f87a`. An older failed poll marked the monitor offline after a newer success, even though the newer reading stayed visible. A scan accepted with HTTP 202 appeared to have failed when its follow-up state request failed. The next poll showed the pending scan with only one scan POST recorded.

The fixtures also confirmed that a late successful response could not replace a newer reading, a current poll failure retained the reading until recovery and an HTTP 409 scan rejection showed the Bluetooth busy message. The two known defects are explicit expectations for this checkpoint. Phase 3.5.2 should replace them with assertions for correct behavior.

The local host checks passed with formatting, lint, 86 Python tests and the Node simulator. Only browser fixtures and documentation changed. No firmware build, hosted CI run or hardware test was performed.

## 2026-12-23 - Phase 3.5.2 request ordering and acknowledgements

The [Edge suite](UI_DEV.md#check-a-change) now requires correct behavior for both [previously reproduced defects](#2026-12-22---phase-351-browser-request-fixtures). A late success or failure could no longer overwrite a newer state result. An accepted scan remained acknowledged when its reload failed, while a simulated HTTP 409 still showed the Bluetooth busy message.

The fixtures also checked a failed poll overtaking an accepted refresh's reload, a saved interval, a rename and a removal. After recovery the dashboard showed the saved state and the fixture recorded no duplicate scan, settings, rename or removal requests.

[Local verification](DEVELOPMENT.md#local-development-checks) passed with formatting, lint, 86 Python tests, the simulator, Edge, ten native suites and the ESP-IDF 5.5.6 T8 build. The virtual 72-hour run completed 4,320 polls and 11,170 attempts with 2,550 terminal failures. Full state used 21,504 peak tracked bytes with a largest allocation of 1,024 bytes. The monitor store remained 14,120 bytes.

The 0.6.5 image grew from 1,318,000 to 1,319,184 bytes (+1,184), leaving 33% of the slot free. Offline validation returned digest `060ce4b2fdb352a637673a3c4662b6f17e2c52d697394c31c839f744f7855fe6`. All four embedded assets matched the checkout. No hosted CI run, deployment or hardware test was performed.

## 2026-12-23 - Phase 3.5.3 card and detail presentation

Before the change, the [Edge fixture](../tests/web_smoke.mjs) opened details 1.5 seconds after the summary arrived. A check reported as two seconds old appeared three seconds old, and the next check appeared due in 29 seconds instead of 30. With separate receipt times, the panel showed two seconds and 30 seconds as expected.

The browser tests advanced a controlled clock to the stale limit and one millisecond beyond it. The card and detail estimate expired independently. The panel kept keyboard focus, hid the estimate and returned current and power to neutral colors after a detail failure or delayed reply while offline. A simulated restart with details open cleared the readings and history. The [shared examples](../tests/api_fixtures.mjs) matched simulator names, charge percentages, signed currents and activity. The 320-pixel card layout and 390-pixel details screenshot were also inspected.

[Local verification](DEVELOPMENT.md#local-development-checks) passed with formatting, lint, 86 Python tests, the simulator, Edge, ten native suites and the ESP-IDF 5.5.6 T8 build. The virtual 72-hour run again completed 4,320 polls and 11,170 attempts with 2,550 terminal failures. Full state remained 19,934 bytes with 21,504 peak tracked bytes and a 1,024-byte largest allocation. The monitor store remained 14,120 bytes.

The 0.6.5 image grew by 704 bytes to 1,319,888 bytes (+1,888 since Phase 3.4), leaving 33% of the slot free. Offline validation returned digest `f3f057a76189366c44a4222080c0b17330906f89c88ec16b1f806a234fc990e8`. All four embedded assets matched the checkout. No hosted CI run, deployment or hardware test was performed.

## 2026-12-23 - Phase 3.6.1 BLE regression coverage

**3.6.1a · Discovery.** The [discovery cases](../tests/battery_discovery_cases.hpp) supplied synthetic parsed fields to the real scan callback. They checked address order and type, merging, name and manufacturer hints, owned copies of mixed-width UUIDs, service overflow, candidate replacement, drops and serial index invalidation. The SDK parser and radio were simulated. AddressSanitizer and UndefinedBehaviorSanitizer passed.

The complete local checks passed with 86 Python tests, Node, Edge, ten native suites and the T8 build. The 0.6.5 image matched the 3.5.3 digest and size of 1,319,888 bytes. The map showed 7,168 bytes for discovery entries and 14,120 for the monitor store. With the build's compiler flags and `-fstack-usage`, individual ESP32 frames measured 2,304 bytes for the worker, 720 for the query, 560 for trace formatting and 432 for advertisement processing. These estimates do not measure device headroom.

**3.6.1b · GATT.** The configurable [SDK fixture](../tests/ble_test_sdk.hpp) exercised incomplete profiles, characteristic properties, descriptor range, exact subscription and status bytes, both write modes, start and callback errors, timeout and disconnect. The full local checks and both BLE sanitizers passed again. The T8 image matched 3.5.3.

**3.6.1c · Callback ownership.** Retired GATT callbacks and notifications with reused handles did not change a new read. Tests also covered wrong handles and attributes, detached capture, maintenance exclusion, and a successful decode followed by failed cleanup. The [BLE suite](../tests/battery_ble_test.cpp) passed both sanitizers. The complete local checks passed again and the firmware still matched 3.5.3. The simulated 72 hours covered 4,320 polls and 11,170 attempts. Full state used 21,504 peak tracked bytes and a largest allocation of 1,024 bytes. No hosted CI run, deployment or hardware check was performed for these tests.

## 2026-12-23 - Phase 3.6.2 discovery

The [discovery table](../main/battery_discovery.hpp) keeps NimBLE's UUID representation. The map shows 7,176 bytes including the previous 7,168-byte array and two four-byte counters. Address-based queries use just the converted address. The worker frame dropped from 2,304 to 2,160 bytes. Query and advertisement frames remained 720 and 432 bytes. An isolated host probe produced identical output for 118 synthetic USB records before and after extraction.

Full local checks, BLE sanitizers and clang-tidy passed. The monitor store, HTTP memory measurements and simulated 72-hour counts matched 3.6.1. The local 0.6.5 T8 image grew by 112 bytes to 1,320,000 bytes, with 33% free. No hosted CI or hardware validation was performed.

## 2026-12-23 - Phase 3.6.3 BLE diagnostics

The [serial formatter](../main/battery_diagnostics.cpp) receives borrowed data after the worker detaches the trace. The extended fixture checks exact completion fields, output order and a failed scan JSON allocation. A temporary probe compared 117 synthetic USB records, including 27 completions. Output was byte-identical before and after extraction.

Full local checks, BLE sanitizers and clang-tidy passed. The worker and query frames measured 2,144 and 704 bytes. Trace formatting grew from 560 to 576 bytes and the new read formatter uses 64 bytes. These are compiler estimates for individual frames. Discovery storage, monitor store, HTTP memory and virtual 72-hour results matched 3.6.2.

The local T8 image shrank by 48 bytes to 1,319,952 bytes, 64 bytes above 3.5.3, with 33% free. Offline validation identified version 0.6.5 and digest `43485867a50815b48ff4926f7ad69c1fb004e6fe614e4f38d579dc664d0d2f95`. All four embedded assets matched the checkout. No hosted CI run, deployment or hardware check was performed.

## 2026-12-23 - Phase 3.6.4 USB correlation

Synthetic replies reproduced acceptance of a result without admission, a wrong read index and a previous client's same-index result. The [USB helper](../tools/device.py) now checks for an idle worker once after opening and synchronizing. The worker flushes the terminal result before clearing busy. Under the documented single-client workflow this separates old output without a new firmware token. The status check does not reserve the worker. A subsequent busy rejection still fails the command.

The [serial tests](../tests/test_host_tools.py) cover early completion, stale pongs, missing or duplicate replies, incorrect operation and index, inconsistent statuses, mixed diagnostics, busy rejection and preservation of earlier attempts. A temporary replay sent the native fixture's 27 result groups through the Python matcher in both orders relative to acceptance and pong. All 54 matched.

The complete local checks passed with 91 Python tests, Node, Edge, formatting, lint, ten native suites and the ESP-IDF 5.5.6 T8 build. Simulated 72-hour results stayed at 4,320 polls, 11,170 attempts and 2,550 terminal failures. The 19,934-byte HTTP state used 21,504 peak tracked bytes and a largest allocation of 1,024 bytes. The monitor store remained 14,120 bytes. The local image matched 3.6.3. Hosted CI, physical USB captures and deployment remain unverified for Phase 3.6.

## 2026-12-23 - Phase 3.7 integration on 0.6.6

Synthetic images with recomputed checksums and digests exposed a host acceptance of a version missing its NUL terminator. Mock status replies also reproduced false confirmation with an unexpected board, missing or wrong partition and non-boolean confirmation. After tightening [host validation](../tools/ota.py), all 14 Python OTA tests and both native OTA suites passed. The previous 0.6.5 image still passed offline validation.

The board identity changes passed 54 targeted Python tests and all ten native suites before the version change. The generated project and flash plan both targeted `esp32`. The four standalone recorder scripts passed a Python 3.8 syntax check and started the recorder's help command without site packages using the current host Python. This did not exercise the NAS interpreter or a network recording.

The [complete local checks](DEVELOPMENT.md#local-development-checks) passed with formatting, lint, 99 Python tests, the Node simulator, ten native suites, the SSH ESP-IDF 5.5.6 build and headless Edge. Edge checked generation retention across a failed rescan and registration. It also replayed the native HTTP handlers' synthetic state and detail responses. A 73% reading remained visible during the pending retry and terminal failure. Recovery displayed 72% with live power styling.

Clang-tidy passed on the portable core and decoder, the monitor, HTTP, BLE and OTA sources with SDK stubs where needed. AddressSanitizer and UndefinedBehaviorSanitizer passed on BLE, HTTP resources and both OTA suites. No compiler warnings appeared in the incremental build log. The rollback bootloader had 2,592 bytes free before the partition table. The native BLE callbacks are synchronous. Physical callback timing and actual cleanup fault recovery remain unverified.

The virtual 72-hour exercise completed 4,320 polls, 11,170 attempts and 2,550 terminal failures. Full state remained 19,934 bytes with 21,504 peak tracked bytes and a 1,024-byte largest allocation. Static DRAM remained 38,500 bytes of data and 33,912 bytes of BSS, including the 14,120-byte store and 7,176-byte discovery table. ESP32 compiler frame estimates remained 2,144 bytes for the BLE worker and 704 for the query. These individual frames cannot establish task headroom.

The local 0.6.6 application was 1,319,952 bytes with 33% of the slot free, unchanged from 3.6 and 3,840 bytes above the [deployed 0.6.5 build](#2026-12-18---dashboard-changes-before-deploying-065). All four embedded assets matched the checkout. Offline image validation returned digest `5f0a9f0084a7795f65adddf8591fd14ad2dfe3e2f2ff64269d115a04ee0b1cf1`. No hosted CI run, upload, flash, device restart or physical acceptance test was performed for this candidate.

## 2026-12-23 - Short T8 run on 0.6.6

The user reported a successful short test and supplied `build/ttgo-t8/soak-20261223T191233133998Z.jsonl`. All 150 paired polls at two-second intervals succeeded. Every HTTPS response confirmed boot with version 0.6.6 and the [local build digest](#2026-12-23---phase-37-integration-on-066). Both uptime series increased throughout, from about 2 h 9 min to 2 h 14 min. No BLE fault, cleanup stage or state build failure was reported.

All four batteries had successful last checks in every snapshot. Five polls saw BLE busy. The first snapshot already contained four scheduled operations with a first-attempt `connect_failed`. Two succeeded on retry and two failed twice. No additional retry or terminal error appeared during recording, so it did not exercise sample retention during a failure. The recorder does not establish the update method, slot change or individual USB and dashboard acceptance steps.

The lifetime heap minimum fell from 20,388 to 12,884 bytes. At the final drop, HTTP sampled 32,456 bytes free and the next poll sampled 60,100. Median HTTPS free heap was 39,756 bytes and the median largest block was 34,816 bytes. With state buffered, minimum free heap was 23,648 bytes and minimum largest block was 14,848 bytes. The longest reported state build took 30,722 µs. Minimum unused stack was 2,184 bytes for main, 5,312 for BLE, 4,844 for HTTP and 5,124 for HTTPS. Compare a longer recording with the [0.6.5 four-pack run](#2026-12-21---four-pack-monitoring-on-065).

## 2026-12-27 - Four-pack monitoring on 0.6.6

The user supplied `build/ttgo-t8/soak-20261223T192144917537Z.jsonl` from the [paired recorder](DEVELOPMENT.md#read-only-hardware-run). The 72-hour recording covered 8,633 polls from December 23 at 19:21:44 to December 26 at 19:21:16 UTC. All 8,616 successful HTTPS responses confirmed the [0.6.6 build](#2026-12-23---phase-37-integration-on-066). Both uptime series increased throughout, from 2 h 18 min to 74 h 17 min. No state build failed.

All 8,618 HTTP snapshots showed four registered batteries and an available monitor. None reported a BLE cleanup fault or a retained cleanup stage. The first snapshot already contained three retried jobs. Excluding those, 238 scheduled refreshes retried a failed connection. Of these, 203 succeeded on retry and 35 failed twice. All 35 observed periods with a failed last check ended with four successful checks 5–5½ minutes later. All 351 failed pack observations retained the previous sample time and values. No samples were dropped or changed. Actual cleanup fault recovery remains verified only in simulation.

Both requests succeeded in 8,615 pairs (99.79%). Of 18 failed pairs, 14 lost both responses, three lost HTTPS alone and one lost HTTP alone. The longest gap between successful pairs was 120 seconds. Seventeen failures occurred in the first ten hours. The last 6,267 pairs succeeded over 52 hours. The log cannot locate the cause. Median and 95th percentile latencies on successful requests were 199 and 265 ms for HTTP and 1,271 and 1,337 ms for HTTPS.

### Heap pressure during paired polling

The reported minimum since boot started at 12,884 bytes. All three new lows appeared in successful pairs with BLE busy in the HTTP snapshot. The table gives poll start times. HTTP and HTTPS sample at different points in each poll.

| UTC | Minimum since boot | HTTP free | HTTPS free | HTTPS largest block |
| --- | ---: | ---: | ---: | ---: |
| Dec 23 21:33:21 | 3,256 | 20,112 | 39,768 | 29,696 |
| Dec 25 19:19:05 | 2,748 | 19,740 | 39,736 | 34,816 |
| Dec 26 17:53:12 | 2,004 | 18,696 | 39,736 | 11,264 |

On the following poll after the last low, HTTP free heap returned to 57,208 bytes and the HTTPS largest block to 28,672. The [reported minimum](DEVELOPMENT.md#usb-heap-measurements) combines regional low points. It cannot establish instantaneous free memory, an allocation failure or the responsible operation. All five HTTP observations below 25,000 bytes saw BLE busy. The [0.6.5 run](#2026-12-21---four-pack-monitoring-on-065) had none. The two workloads differed, including zero discovery entries on 0.6.6 versus four for most of 0.6.5.

Daily medians in bytes for successful pairs with 24 operations and BLE idle at the HTTP snapshot showed no sustained decline.

| Elapsed hours | Pairs | HTTP free heap | HTTPS free heap | HTTPS largest block |
| --- | ---: | ---: | ---: | ---: |
| 0–24 | 2,790 | 60,628 | 39,780 | 32,768 |
| 24–48 | 2,817 | 60,800 | 40,144 | 32,768 |
| 48–72 | 2,815 | 60,548 | 39,764 | 32,768 |

With state buffered, minimum free heap was 13,556 bytes and minimum largest block was 11,264 bytes. The longest reported state build took 35,384 µs. Minimum unused stack was 2,008 bytes for main, 5,200 for BLE, 4,620 for HTTP and 4,868 for HTTPS.
