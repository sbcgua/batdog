# Batdog

ESP32 firmware for monitoring Redodo 12.8 V, 100 Ah RG24 Bluetooth batteries. The agreed design targets ten registered batteries, a responsive iPhone/laptop web interface, and one-time USB Wi-Fi setup. See [the plan](docs/PLAN.md) and [architecture/verification notes](docs/NOTES.md).

**Phase 1 is complete and verified on the TTGO T8 v1.8.** Firmware 0.1.0 builds with ESP-IDF v5.5.6, flashes through COM4, and passes ping/pong, malformed-input recovery, software reboot, serial-port reopen, and a repeat after physically unplugging/reconnecting USB. Wi-Fi, BLE, and the web monitor follow in later phases.

Verified hardware: ESP32-D0WD revision 1.0, two cores, 40 MHz crystal, 4 MB flash, and a CP210x USB-to-UART bridge. The application binary is 185,456 bytes; initial free heap was 301,508 bytes. These observations replace assumptions based solely on the generic T8 product page; external PSRAM has not been tested or required.

## Build environment

Builds use the official `espressif/idf:v5.5.6` Linux container through WSL's `wslc`. Docker Desktop and a native ESP-IDF installation are not needed. Flashing and serial debugging run directly on Windows in a project-local Python environment.

Prerequisites:

- Windows with WSL/wslc working in your normal terminal. WSL/wslc 3.0.3.0 is installed here; `wslc run --rm hello-world` was confirmed by the user.
- Python 3.10 or newer with pip/venv for the host tools. Python 3.14 and the recorded dependency lock were verified on this machine. To use another interpreter for a fresh host setup, pass its path to the setup script.
- TTGO T8 connected using a USB data cable; its current port is COM4.
- Internet access for the initial container pull and host dependency installation. Later builds reuse the cached image.

Run all commands below from the repository root in a normal Windows PowerShell terminal. Commands launch a new PowerShell process with `RemoteSigned` for the local scripts, without changing the machine's execution policy or loading your profile. The quoted forward-slash script paths also work when launching these PowerShell scripts from Git Bash; unquoted Windows backslashes can be consumed by Bash.

### Build firmware

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File "./tools/build.ps1"
```

On first use, the script pulls the versioned image and saves its immutable registry digest to `tools/idf-image.lock.json`. Subsequent builds use that digest. Commit the generated lock after the first successful build. The script checks the SDK version inside the image and verifies that Windows can see `build/ttgo-t8/flasher_args.json` afterward.

Outputs are under `build/ttgo-t8/`, including `batdog.bin`, bootloader, partition table, generated SDK configuration, flash metadata, and `build-environment.json`. The build does **not** flash or open the serial port. The first pull can take time and disk space.

The build wrapper mounts this repository at `/project` and invokes `python /project/tools/container_build.py` through the image's normal ESP-IDF entrypoint. The Python helper runs `idf.py -B /project/build/ttgo-t8` with the target-specific generated configuration and the checked-in defaults. Container runtime details are kept out of firmware code.

To repeat the container invocation manually after the image lock exists:

```powershell
$image = (Get-Content .\tools\idf-image.lock.json -Raw | ConvertFrom-Json).image
$projectPath = (Get-Location).Path
wslc run --rm --mount "type=bind,source=$projectPath,target=/project" --workdir /project --env IDF_TARGET=esp32 $image python /project/tools/container_build.py
```

### Install the isolated Windows host tools

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File "./tools/setup-host.ps1"
```

To choose another installed Python interpreter:

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File "./tools/setup-host.ps1" -Python 'C:\Path\To\Python\python.exe'
```

This creates `.tools/venv` and installs esptool 5.1.0 and pyserial 3.5 there. The first successful installation records all resolved dependency versions in `tools/host-requirements.lock.txt`; commit it after validation. Later setup runs install from that lock. No global Python packages or environment activation are needed. The image lock and dependency lock are intentionally tracked once generated; build output and the virtual environment are ignored by Git.

### Identify and flash the T8

Close other serial monitors first: only one process can own COM4.

```powershell
./.tools/venv/Scripts/python.exe ./tools/device.py ports
./.tools/venv/Scripts/python.exe ./tools/device.py info --port COM4
./.tools/venv/Scripts/python.exe ./tools/device.py flash --port COM4
```

The information command probes the actual chip and flash. Confirm the target is the original ESP32 with at least 4 MB flash before flashing this layout. Flashing replaces the board's existing application, bootloader, and partition table. This phase does not perform a full flash erase. Initial project flashing also writes the OTA selection metadata; later firmware-only updates will need their own procedure to preserve slot state.

The flash helper reads offsets, filenames, and flash settings from the generated `flasher_args.json`, translates file paths to Windows, and rejects wrong-target, missing, overlapping, out-of-range, or outside-build images. It does not depend on container-only Linux paths or manually copied offsets. Upload speed defaults to 460800; for unreliable cables/bridges retry with:

```powershell
./.tools/venv/Scripts/python.exe ./tools/device.py flash --port COM4 --flash-baud 115200
```

The conservative defaults are ESP32, DIO, 40 MHz flash, 4 MB, UART0 at 115200 8N1, and no required PSRAM. The partition table already reserves two 1.875 MiB application slots for later OTA; no OTA endpoint exists yet. Do not use this firmware as a validated Stamp Pico or C3 build: hardware rollout remains a later phase.

## Verify serial debugging

After flashing:

```powershell
./.tools/venv/Scripts/python.exe ./tools/device.py smoke --port COM4
```

The automated check synchronizes with a unique ping token, checks status, verifies ten tokenized pings, exercises invalid/oversized-input recovery, requests a software reboot, captures its new boot banner, verifies ten more pings, then closes/reopens COM4 and checks another reply. It returns nonzero on failure. Boot noise, a partial USB read, or an old pong cannot count as a matching response.

Timestamped transcripts are saved to `build/ttgo-t8/serial-smoke-*.log`; an explicit path can be supplied with `--log`. Logs and diagnostics in this phase contain no Wi-Fi credentials.

For a live view of diagnostics (this command deliberately requests a software reboot to capture the banner):

```powershell
./.tools/venv/Scripts/python.exe ./tools/device.py monitor --port COM4
```

Press Ctrl+C to close it. For an interactive terminal instead:

```powershell
./.tools/venv/Scripts/python.exe -m serial.tools.miniterm COM4 115200 --raw --eol LF --dtr 0 --rts 0
```

Press Ctrl+] to exit miniterm. Available commands, terminated by Enter, are:

| Command | Response |
| --- | --- |
| `ping` | `pong` |
| `ping example-1` | `pong example-1` |
| `status` | Board, uptime, free heap and minimum free heap |
| `reboot` | `rebooting`, followed by boot diagnostics and `ready ...` |
| `help` | Command list |

Ping tokens accept 1–48 letters, digits, hyphens, or underscores. Lines are bounded to 127 printable characters; rejected input is discarded through the next newline so the next command can recover. Arbitrary input is not echoed back.

The boot log reports firmware/SDK/build identity, chip model/revision/core count, detected flash size, reset reason, and available heap. After the automated check, a manual power-cycle/reconnect check is still useful: reconnect the T8, confirm its COM port, and rerun `smoke`.

## Host checks without a board or SDK

```powershell
python -m unittest discover -s tests -v
python -m compileall -q tools tests
```

These check the host flash-plan validation and serial response handling. They do not compile the firmware or substitute for the physical ping/pong test.

## Troubleshooting and current verification limits

- If `wslc` fails, first run `wslc run --rm hello-world` in the same terminal. The current agent shell returns `ERROR_FILE_NOT_FOUND`, while the user has successfully built this project in a normal terminal. Container image, bind mount, SDK invocation, and Windows artifact visibility have therefore been validated through that manual build; autonomous container execution from the agent remains unavailable.
- If COM4 is busy, close miniterm/other monitors and retry. If the board changed ports, use `device.py ports` and pass its new port explicitly.
- If the bootloader connection fails, try 115200 upload speed, a known USB data cable, and the board's BOOT/EN buttons as needed. No pin rewiring is part of this phase.
- Both generated locks now exist and were verified by a successful build/flash and host dependency check. Keep `tools/idf-image.lock.json` and `tools/host-requirements.lock.txt` with the source to reproduce this setup.

The phase-1 flash and serial evidence is saved locally in `build/ttgo-t8/flash-phase1.log`, `serial-phase1.log`, and `serial-phase1-power-cycle.log`. Build output is ignored by Git; the durable results and artifact fingerprint are recorded in [docs/NOTES.md](docs/NOTES.md).

Future deployment uses one-time USB Wi-Fi provisioning and retained credentials: normal use will need only a 5 V supply, with no attached computer or USB data connection. Battery BLE, Wi-Fi, web UI, Pico rollout, protected OTA, periodic monitoring, MQTT, and C3 validation are outside the current smoke-test implementation.
