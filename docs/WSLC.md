# Build firmware with the Windows SSH builder

Windows handles editing, USB flashing and serial diagnostics. A persistent `wslc` container holds the pinned ESP-IDF toolchain. The local SSH service accepts only `probe` and `build`. Neither command flashes a board.

## Start and build

Follow the [setup guide](SETUP.md) to create the host Python environment. From the repository root in Windows PowerShell, start the builder and check the connection.

```powershell
./tools/build-container.ps1 -Action Start
./tools/build-container.ps1 -Action Probe
```

Start is the default action. The first run uses the [locked SDK image](../tools/idf-image.lock.json) and downloads packages for the [SSH server](../tools/ssh-builder/). Later starts reuse the saved container and previously authorized identity. The probe should print `BATDOG_BUILDER_OK`, `builder` and `ESP-IDF v5.5.6`.

```powershell
./tools/build-container.ps1 -Action Build
```

The [build script](../tools/container_build.py) runs native tests before compiling firmware. Check the exit code before using `build/ttgo-t8/batdog.bin`. A failed build can leave an older image in place. Each attempt replaces `build/ttgo-t8/build-ssh.log` and keeps dated logs and JSON metadata alongside it.

Run one build at a time. The SSH lock covers builds through this service only. Mixing in the older one-shot `tools/build.ps1` workflow can leave root-owned output that the builder cannot update.

## Manage the container

Run the command for the action you need in a terminal with access to `wslc`.

| Action | Command |
| --- | --- |
| Inspect the saved container | `./tools/build-container.ps1 -Action Status` |
| Stop it between sessions | `./tools/build-container.ps1 -Action Stop` |
| Restart it | `./tools/build-container.ps1` |
| Remove it after a recipe change | `./tools/build-container.ps1 -Action Remove` |

Remove preserves client keys, the server host-key volume and build files. Run Start to recreate the container. If the wrapper is blocked by local script policy, the documented process-scoped invocation is

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File ./tools/build-container.ps1
```

The default endpoint is `127.0.0.1:2222`. To choose another port, pass `-Port 2223` on the first Start and use the same value for subsequent starts. The launcher verifies the loopback binding and stops the container if it cannot confirm it.

## Build from another Windows account

An account with access to the SSH endpoint and its own authorized key can probe and build without direct runtime access. If the account cannot read the original client key, prepare a separate project key under that account.

```powershell
./.tools/venv/Scripts/python.exe tools/ssh_builder.py prepareagent
```

Check the requested account and public key, then authorize it from the account managing the container.

```powershell
./tools/build-container.ps1 -Action AuthorizeAgent
```

Return to the build account and run

```powershell
./.tools/venv/Scripts/python.exe tools/ssh_builder.py probe
./.tools/venv/Scripts/python.exe tools/ssh_builder.py build
```

The launcher keeps local keys, the host pin and checkout-specific state under the ignored `.tools/ssh-builder/` directory. The container mounts the checkout, masks `.tools` and mounts the public-key directory separately as read-only. Client private keys stay on Windows. The unprivileged builder runs project code and can write the checkout, so use a trusted checkout.

## Troubleshoot

| Symptom | Next step |
| --- | --- |
| Missing state after cloning | Run host setup and Start in this checkout. The container ID and keys are local. |
| Connection refused or timeout | Run Start, then Probe. If it still fails, inspect Status and the logs below. |
| Connection denied before SSH authentication | Check local network and runtime permissions. Key authorization only helps after the connection reaches SSH. |
| `Permission denied (publickey)` after agent access previously worked | In your normal PowerShell terminal at the repository root, run `./tools/build-container.ps1 -Action AuthorizeAgent` to reauthorize the existing agent key. Then retry Probe from the agent account. |
| First-time agent access or `No agent public-key request` | Follow [Build from another Windows account](#build-from-another-windows-account) to prepare and authorize the key. |
| Unexpected host key or binding | Inspect `.tools/ssh-builder/inspect.json` and container logs. Keep the saved `known_hosts` pin while investigating. |
| Another build is running | Wait for the active build to finish. |
| Probe succeeds but compilation fails | Inspect the first build error in `build/ttgo-t8/build-ssh.log`. Check output ownership if switching build methods. |

Read the last 50 container log lines in PowerShell.

```powershell
$builderState = Get-Content -LiteralPath .tools/ssh-builder/container.json -Raw | ConvertFrom-Json
wslc logs --tail 50 $builderState.container_id
```

See the [builder investigation](archive/WSLC.md) for the original runtime and account-isolation findings.
