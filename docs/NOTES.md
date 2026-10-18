# Durable research and architecture notes

## 2026-10-17: initial investigation

The workspace was empty and was not a Git repository. No applicable AGENTS.md was found in the workspace or inspected ancestor directories. No firmware, setup, serial exchange, or battery test has been performed.

Read-only host inspection found Python at `C:\Python314\python.exe`, Git, VS Code, and an enumerated COM4 port. Docker, PlatformIO, and idf.py were not found on PATH; this does not prove they are absent elsewhere. Enumeration confirms the port exists, not that flashing or serial exchange works. Use a Python version supported by the selected toolchain; do not assume the existing interpreter is compatible with every dependency.

## Hardware evidence

- [LILYGO T8 documentation](https://wiki.lilygo.cc/products/t8-series/t8/) describes an ESP32-WROVER board with 4 MB flash and PSRAM, including a v1.8 revision. Verify the actual attached module and memory before enabling board-specific features. Its example Huge APP partition layout excludes OTA and is unsuitable if we reserve dual application slots.
- [M5Stamp Pico documentation](https://docs.m5stack.com/en/core/Stamp-Pico) identifies ESP32-PICO-D4, 4 MB flash, and a required external USB-TTL downloader for initial flashing. This is the same original ESP32 processor family as WROVER, packaged differently. The user identified their board as M5Stack Stamp Pico v1.0 and supplied this documentation link, with some uncertainty about the link. The user subsequently confirmed that they have the USB-to-TTL programmer. Confirm physical module and wiring before flashing; get the T8 working first.
- [M5Stamp C3 documentation](https://docs.m5stack.com/en/core/Stamp-C3) identifies ESP32-C3, a single-core RISC-V processor and 4 MB flash. It needs a different build target from the original ESP32.
- [Espressif BLE overview](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/ble/overview.html) lists NimBLE support for both ESP32 and ESP32-C3 and notes its lower heap/flash requirements compared with Bluedroid. This supports a shared BLE implementation, subject to target-specific validation.

## Protocol evidence and unknowns

The user requires at least five batteries and does not currently expect more than ten. Clients are iPhone and laptop browsers. The installed phone app is Redodo on iPhone; it shows no technical BLE name. A user-reported serial starts `BDR12100-BNN-B6Q...`. Record this only as a label/model clue, not proof of the BLE protocol, name, or address. Discover advertisements with the stage-2 ESP32 scanner. Plan scale checks with five/ten fixtures and distinguish those from actual tests on the couple of batteries available nearby.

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

Read-only checks now identify the execution context: `whoami` reports the dedicated `codexsandboxoffline` account, and the user's Codex config has `[windows] sandbox = "elevated"`. Installed CLI version is 0.163.0. `wslc version` succeeds, but image listing still returns ERROR_FILE_NOT_FOUND and WSL distribution enumeration returns E_ACCESSDENIED. The legacy sandbox uses a separate restricted account; its execution context differs from the normal user terminal where the complete ESP-IDF build succeeded. This strongly implicates that sandbox boundary; it does not establish a broken WSL install or firmware tooling failure.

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

Per the user's request, the battery inventory (names, addresses, current scan indices, and signal snapshots) lives separately in `docs/batteries.local.txt`, ignored by Git. Do not duplicate that inventory in tracked docs. Captures: `ble-phase2-scan.json` and `serial-phase2-scan.log`, also ignored as build output. Indices apply only to the current in-memory table. One confirmed nearby battery is selected for the first read; the user's repeated closest-battery identifier does not establish the second closest identity. Actual decoder compatibility, sample meanings, repeated reconnect behavior, and app comparisons remain unverified.

### First real GATT read and receive-buffer correction, 2026-10-18

Three sequential attempts selected the confirmed nearby battery. The first connection failed after about 491 ms with disconnect reason 574; the worker remained usable. The next two attempts connected, discovered FFE0 handles 14..22, FFE1 notification value handle 16 and CCCD 17, FFE2 write handle 19, and FFE3 value handle 21. CCCD subscription and the known status-request write succeeded. Notifications arrived afterward (seven and twelve respectively), but the firmware recorded each as zero bytes, so both attempts timed out after about 9.2 seconds including discovery and cleanup. Disconnect completed, the next attempt could reconnect, and concurrent UART ping succeeded on every attempt. Captures: `serial-phase2-read-first.log` and `ble-phase2-read-first.json`. No sample was decoded or validated.

The receive handler used `OS_MBUF_PKTLEN`, which requires a packet header and must not be assumed valid for every notification payload. Changed it to `os_mbuf_len`, measuring the actual chain before bounded `os_mbuf_copydata`, with a null-buffer guard and a first-notification diagnostic reporting head/chain length and packet-header presence. The [upstream mbuf API](https://raw.githubusercontent.com/apache/mynewt-core/master/kernel/os/include/os/os_mbuf.h) documents this distinction. A rebuild and hardware retry are required to confirm whether this explains the empty captures.

An additional SDK message reported dropped ATT opcode 0x02 (MTU exchange request). Current configuration disables the peripheral role and consequently GATT server support. Notifications still arrived at the default MTU; no change to MTU/server configuration is made until the buffer correction is tested, keeping that observation separate from the empty-payload diagnosis.

### Receive-length hypothesis tested; MTU handler correction prepared, 2026-10-18

The user's corrected build succeeded. App image: 526,480 bytes, SHA-256 `7d8449127b87daa09ea39808b1de2a4bebd2c1e2b50c431844e7c180fd591dd0`. Agent flashed it with hash verification and repeated the full serial smoke check successfully. A new scan found three of the four known batteries; the fourth was not seen in that scan. Current temporary indices are recorded in the ignored local reference. Logs/captures use the `phase2-rxfix` prefix under build/ttgo-t8.

On the selected nearby battery, two attempts connected/subscribed and received 17 and 6 notifications, respectively; both timed out in about 9.4 seconds. A third attempt failed to establish its connection after 411 ms. A single attempt on a second user-confirmed battery connected/subscribed and received 27 notifications, also timing out. All concurrent pings passed. The new diagnostic reports `head=0 chain=0 packet_header=1`: payloads are genuinely empty at the callback, and changing how the chain length is measured did not resolve them. No sample or valid raw frame was captured. Checking the SDK event layout found no alternate payload field; a stale example comment mentioning attr_data is not an API declaration. Memory optimization has not been established as the cause.

Both batteries also sent ATT opcode 0x02, which the current stack dropped because no handler was compiled. The [Espressif ATT dispatch table](https://raw.githubusercontent.com/espressif/esp-nimble/nimble-1.6.0-idf/nimble/host/src/ble_att.c) gates incoming MTU requests on BLE_GATTS. The [ESP-IDF 5.5 Kconfig](https://raw.githubusercontent.com/espressif/esp-idf/release/v5.5/components/bt/host/nimble/Kconfig.in) makes GATT server support depend on the peripheral role. Firmware 0.2.1 therefore compiles both capabilities so incoming MTU requests can be answered. Application behavior remains outgoing connections only: there is no advertising start or battery-control service. Added negotiated-MTU event logging and the actual ATT MTU alongside each status request. This corrects an observed missing protocol handler; its effect on empty notifications remains a hypothesis until the next hardware run.

The build helper now saves selected headers and ATT sources from the pinned SDK to ignored build/ttgo-t8/sdk-reference. This enables precise local source inspection despite unavailable agent access to wslc, and avoids selecting a header based only on a newer SDK's web source. The 0.2.1 rebuild has been requested while notes are updated; do not claim that version flashed or telemetry validated yet.
