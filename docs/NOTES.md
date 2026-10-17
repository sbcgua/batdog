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
