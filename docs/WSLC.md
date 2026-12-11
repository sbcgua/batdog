# Agent access to wslc

Investigation reopened at the user's request on 2026-10-20. This file owns the sandbox investigation; leave the concurrent battery work and its shared notes alone.

## Final summary

**Use this section for normal operation; the investigation history below explains earlier failures.** Windows remains the editing, flashing, and serial-debugging host. A persistent container holds the pinned ESP-IDF v5.5.6 SDK and mounts this checkout at `/project`. The Windows agent requests builds over SSH at `127.0.0.1:2222`, as the restricted container user `builder`. Only `probe` and `build` are accepted. The agent does not need direct wslc access, Full Access, MXC, or USB forwarding.

**Recovery verified on 2026-12-10:** the saved container was stopped (SSH connection refused). A narrowly approved command-runner invocation of `powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File ./tools/build-container.ps1` successfully started that existing container and restored its saved agent authorization. The user also confirmed startup. Authenticated probe/build then passed as `builder` with ESP-IDF v5.5.6. No container recreation, key rotation, ACL/sandbox configuration change or unrestricted SSH was needed. If this scoped runner approval is available for a future authorized build, Start need not always be handed back to the user; otherwise use the normal-terminal workflow below. Default workspace runtime restrictions remain, and SSH still accepts only probe/build. Scoped approved direct LAN HTTP/TLS/browser checks also worked in this session, although the runner uses a routed private-subnet path unsuitable for end-to-end mDNS validation. Never turn the compiler into a network proxy.

**Reconnect verified on 2026-11-14:** the first agent probe reached SSH but failed with `Permission denied (publickey)`. The existing agent key was reused; after the user ran `./tools/build-container.ps1 -Action AuthorizeAgent`, the authenticated agent probe passed again (BATDOG_BUILDER_OK, builder, ESP-IDF v5.5.6). No key rotation, host-key replacement, container recreation, or sandbox change was needed. The saved 0.3.0 artifacts and current sources matched their build manifest, so no rebuild was necessary; the main task then flashed and smoke-tested that image.

**Verified on 2026-10-22:** the main agent's SSH/SDK probe and real firmware build both passed. The resulting image identifies as Batdog 0.3.0 / ESP-IDF v5.5.6 / ESP32, 1,048,784 bytes; image checksum/hash and Windows flash-plan validation passed. The native C++ protocol tests and all 44 Windows host tests passed. The image has not been flashed. Keep the existing Windows sandbox configuration; the successful agent execution used `codexsandboxoffline`. The normal user and agent have separate project-only private keys in ignored `.tools/ssh-builder/private/`. Public keys and local connection state are also under `.tools/ssh-builder/`; server host keys persist in a named container volume. Preserve this ignored state across sessions. The container masks `.tools` from its project mount.

The first build needed two ordinary-user compatibility fixes in `tools/container_build.py`: writable SDK bookkeeping under `/home/builder/.espressif-batdog` with links to the pinned binaries, and process-local Git trust for the exact root-owned SDK/OpenThread repositories. Old root-owned build output was preserved in `build/history/legacy-root-20261022T200400322Z`; a fresh Windows-created output directory is writable by `builder`. Earlier capture/log files were also copied back into the active output directory for continuity. Prefer the SSH workflow for user builds too; alternating with the root-run one-shot build can recreate the ownership problem. No SDK ownership, Windows ACL, sandbox policy, or container recipe change was required.

Complete success evidence: `build/ttgo-t8/build-ssh-20261022T200907230788Z.log` (128,860 bytes), matching run JSON, `-image-info.txt`, and `-artifacts.json` with image/source hashes. The current `build-ssh.log` matches that archived log byte-for-byte. These files are ignored by Git; tracked verification details are in NOTES.md. A separate firmware instruction-RAM overflow was resolved in `sdkconfig.defaults`, as described there.

### What the user runs

Run from this checkout in a normal Windows PowerShell terminal. Start once when needed; the container then stays running until stopped:

```powershell
./tools/build-container.ps1                  # Start, or restart the saved container
./tools/build-container.ps1 -Action Probe    # Optional user-side connectivity check
./tools/build-container.ps1 -Action Stop     # When finished using the builder
```

If local script policy prevents launching the wrapper, use the existing process-scoped invocation:

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File ./tools/build-container.ps1
```

Start also restores the already-authorized agent public key after a container restart. No repeat authorization is normally needed for the same Windows account and retained state.

### What the main task agent runs

Use a shell without the login profile (`login: false`). Invoke Python directly to avoid this agent's PowerShell script-signing restriction:

```powershell
./.tools/venv/Scripts/python.exe tools/ssh_builder.py probe
./.tools/venv/Scripts/python.exe tools/ssh_builder.py build
```

Probe first after reconnecting or recovering the container. Success includes `BATDOG_BUILDER_OK`, `builder`, and `ESP-IDF v5.5.6`. Build runs the existing `tools/container_build.py`, streams compiler stdout/stderr, and replaces `build/ttgo-t8/build-ssh.log`. Every attempt also retains a dated `build-ssh-<UTC timestamp>.log` and JSON with start/end times and exit code (unknown/null if the client is interrupted). Artifacts remain Windows-visible under `build/ttgo-t8/`. Require exit 0 and inspect the generated image/version before flashing with the existing Windows tooling. Failed builds can leave old images behind. Allow only one build at a time; prefer SSH for both user and agent builds. SSH locking does not cover the legacy root-run `tools/build.ps1` workflow.

### Recovery and troubleshooting

| Symptom | Main agent action / request to user |
| --- | --- |
| Connection refused or timeout | Ask the user to run `./tools/build-container.ps1` in their normal terminal, then retry the agent probe. If it still fails, request Status and container logs below. |
| Missing local builder state or fresh clone | Ask the user to run Start. If the agent identity is absent or unauthorized, follow the key steps below. Ignored keys/state do not follow Git clones. |
| Private-key access denied or `Permission denied (publickey)` | The agent runs `./.tools/venv/Scripts/python.exe tools/ssh_builder.py prepareagent`; ask the user to run `./tools/build-container.ps1 -Action AuthorizeAgent` in their normal terminal, then retry the agent probe. This preserves the user's key and changes no Windows ACLs. |
| `connect ... Permission denied` before authentication | Capture the exact error and `whoami`; this is a connection/policy failure. Key authorization will not fix it. Compare the execution context with the verified legacy setup; do not switch to MXC, grant Full Access, change ACLs, or broaden networking as an automatic retry. |
| Probe passes but compilation fails | Read `build/ttgo-t8/build-ssh.log` and investigate the first underlying compiler/build error. A busy-build message means wait for the existing build to finish. Do not flash old artifacts. |
| Settings/recipe changed | Ask the user to run `./tools/build-container.ps1 -Action Remove`, then Start. Remove preserves keys, host-key volume, and build files. Do not recreate merely for an ordinary compiler error. |
| Host-key mismatch, loopback verification, or server startup failure | Preserve the exact error and inspect the local `inspect.json` plus Status/logs. Investigate before changing anything; do not erase `known_hosts`, disable host verification, or broaden the listener to suppress the error. |

For Status/logs, ask the user to run these read-only commands in their normal terminal and share the output:

```powershell
./tools/build-container.ps1 -Action Status
$builderState = Get-Content -LiteralPath .tools/ssh-builder/container.json -Raw | ConvertFrom-Json
wslc logs --tail 50 $builderState.container_id
```

The agent should handle probe/build execution itself. Ask the user only for container lifecycle/authorization or diagnostics requiring their wslc access. No build command flashes the board; keep COM-port operations in the main task's existing coordinated Windows workflow.

## First result (initial investigation)

**This running agent cannot use the container runtime.** `wslc version` works, but `wslc image list` fails before returning images. The user's normal Windows terminal has already built the firmware successfully. A version response does not establish runtime access, and MXC availability does not establish MXC selection or WSL compatibility.

**MXC has now been tested separately:** command startup succeeds (`MXC_OK`, exit 0), but `wslc image list` inside MXC returns `E_ACCESSDENIED`, exit 1. MXC preference alone therefore does not fix runtime access under the tested workspace policy. No working agent-side wslc route has been established, and no restart or persistent configuration change is justified as a proven fix by these results.

Fresh agent checks, using PowerShell with `login: false`:

| Check | Result |
| --- | --- |
| `whoami` | `at-hp23\codexsandboxoffline` |
| `codex --version` | `codex-cli 0.163.0` |
| `wslc version` | `wslc 3.0.3.0` |
| `wslc image list` | `ERROR_FILE_NOT_FOUND`, exit 1 |
| `wsl --list --verbose` | `Wsl/EnumerateDistros/Service/E_ACCESSDENIED`, exit -1 |
| Saved user configuration | `[windows] sandbox = "elevated"`; no `prefer_mxc` setting found |

The sandbox log at `$HOME/.codex/.sandbox/sandbox.2026-10-20.log` explicitly records both:

```text
[2026-10-20 22:00:19.239 codex.exe] MXC availability: true
[2026-10-20 22:00:19.239 codex.exe] Windows sandbox selection: elevated
```

Thus this session is using the legacy sandbox despite detecting MXC. Dedicated-account isolation is a plausible explanation for the legacy user/agent difference. However, the separate MXC runtime probe also failed, so the dedicated account does not explain every observed sandbox failure. The exact denied operation is unproven; do not claim an identified named-pipe, RPC, service-ACL, or network cause from the error text alone.

The initial login-shell probe also encountered an unsigned PowerShell profile. Subsequent probes disable login profiles; the runtime failures persist. `codex` invoked inside this dedicated sandbox account reports that its home directory cannot be found, so launching another Codex from this shell would not reproduce the normal user's context. No nested sandbox or alternate execution route was attempted.

## Supported guidance checked

The [official Windows sandbox documentation](https://learn.chatgpt.com/docs/windows/windows-sandbox) recommends MXC on compatible devices and supplies the scoped startup probe below. It describes `elevated` as a legacy fallback using separate restricted accounts. Its documented preference is `[features] prefer_mxc = true`, retaining `[windows] sandbox = "elevated"` as fallback. Managed policy may prohibit MXC; managed networking additionally requires effective `allow_local_binding = true`.

The [configuration reference](https://learn.chatgpt.com/docs/config-file/config-reference) says standalone CLI MXC preference is disabled by default and command failures do not cause fallback. Explicit `windows.sandbox = "mxc"` fails when unavailable or prohibited. These sources do not establish that wslc works inside MXC on this machine.

## Completed MXC probes

Run from the normal user's PowerShell in this project, not from the current agent's restricted shell. Preserve the managed requirements and workspace permission profile. First isolate command startup:

```powershell
codex -c windows.sandbox=mxc sandbox --include-managed-config --permission-profile :workspace -- cmd.exe /d /c echo MXC_OK
$LASTEXITCODE
```

**User-confirmed result on 2026-10-20:** `MXC_OK` and `$LASTEXITCODE` = `0`, run from the normal user's PowerShell in the project directory. This confirms MXC can start this command with the explicit workspace profile and managed requirements. It does not establish wslc runtime access or switch the existing agent to MXC.

Startup succeeded. The user then ran the separate runtime probe:

```powershell
codex -c windows.sandbox=mxc sandbox --include-managed-config --permission-profile :workspace -- "C:\Program Files\WSL\wslc.exe" image list
$LASTEXITCODE
```

**User-confirmed result on 2026-10-20:**

```text
Access is denied.

Error code: E_ACCESSDENIED
$LASTEXITCODE = 1
```

The two probes isolate the failure beyond basic MXC startup. The absolute executable path was used, so this is not evidence of a missing PATH entry. The probe preserves managed requirements and the workspace profile. A failure under that policy does not prove that all possible policies or future versions fail, but it rules out treating MXC selection alone as the solution here.

## Supported next actions and restart implications

Keep the working user-run `tools/build.ps1` workflow. Do not change `prefer_mxc`, reinstall WSL, restart its services, or restart the ongoing battery task on the assumption that those actions fix this result. No settings were changed, so no configuration-reload restart is needed for this investigation.

The official Windows guidance supports collecting sandbox diagnostics for OpenAI review. This document supplies the reproducer and observed results; add the selected implementation, CLI 0.163.0, WSL/wslc 3.0.3.0, and the user-reported Windows 11 25H2 build 26200.9711. Relevant local logs live under `$HOME/.codex/.sandbox`; review them before sharing because they include command text. No report has been submitted and no diagnostic logs have been uploaded.

The [official WSL guide](https://learn.chatgpt.com/docs/windows/wsl) supports running Codex itself inside WSL2 with Linux sandboxing when the native Windows implementations do not fit the workflow. That is a separate environment migration to evaluate, not a verified repair of Windows wslc access. Linux Codex, its sandbox, and this project's container/build integration would all need verification; invoking the same Windows wslc executable from Linux is not established as a fix. No distro, Linux Codex installation, repository move, or alternate container runtime was installed or configured.

If a later supported fix changes sandbox configuration, reload the Codex host/app server and retest from a fresh agent shell, coordinating any restart with the battery task. The agent cannot change its own enforced execution boundary in the current session.

Before claiming autonomous builds through direct container-runtime access, the new agent must actually list images and run the pinned image with the workspace mount. An explicitly configured remote build service is another architecture, discussed below, and would need its own end-to-end verification. A successful user-run probe alone is insufficient. A full build must be coordinated with the battery task because it replaces shared build artifacts and logs. Continue the established user-run `tools/build.ps1` workflow until agent execution is verified.

## Boundaries and artifacts

No COM4 access, firmware operation, build, package installation, service change, ACL change, sandbox configuration change, or escalation request was made for this investigation. No automatic approval rejection occurred. No edits were made to README, PLAN, NOTES, or RESUME by this investigation. Only this file was added; existing shared changes belong to the other task/user. No commit was created.

## Alternatives discussed after the MXC tests

The user explicitly does not want Codex Full Access. Any proposed container setup must preserve that preference rather than silently replacing the inner sandbox with unrestricted execution.

Viable designs to evaluate:

- Keep the verified split workflow: sandboxed Windows agent edits and uses native serial tooling; the user runs container builds.
- Install the pinned ESP-IDF tools on Windows and keep the native Codex sandbox. This removes container-service access from the build path, at the cost of a second SDK installation and a Windows build entry point. [Espressif Windows installation guidance](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/get-started/windows-setup.html) documents version selection; preserve this project's v5.5.6 requirement.
- Run Codex and ESP-IDF inside a WSL2 distro, retaining Linux sandboxing. This needs separate SDK/setup and USB or serial forwarding verification; unrestricted Docker-daemon access is not needed if the SDK is installed directly.
- Run Codex and the pinned ESP-IDF toolchain together in a development container, with only the project mounted. Build inside that existing container rather than giving the agent a host container-runtime socket or asking it to launch sibling containers. The [IDF image documentation](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-guides/tools/idf-docker-image.html) supports custom images based on the SDK image. Our existing `tools/container_build.py` already runs inside it, but `tools/build.ps1` is a host launcher.

The [official Codex security guidance](https://learn.chatgpt.com/docs/agent-approvals-security) supports retaining the Linux sandbox inside a development container when its namespace/bubblewrap/seccomp requirements are satisfied. This must be tested with the chosen runtime before recommending the setup as compatible. Container isolation does not itself establish inner-sandbox compatibility. For this user, do not use the documented alternative that disables the inner sandbox. Start the environment from the normal user's terminal; the current Windows agent cannot bootstrap it through its denied wslc service access.

Mounting the Windows project directory is supported and already verified by the user's builds. A writable mount permits changes to those actual host files, including private/ignored files in that directory. Keep mounts limited to the project and deliberate persistent caches/authentication; do not mount the entire Windows drive or user profile. Avoid privileged mode and host runtime sockets. [Docker's security documentation](https://docs.docker.com/engine/security/) explains why daemon control can grant access beyond the mounted project.

Serial alternatives:

- **USB forwarding:** [Microsoft's usbipd-win guide](https://learn.microsoft.com/en-us/windows/wsl/connect-usb) documents attaching a selected USB device to WSL2. Windows loses access while attached. In a Docker/OCI setup that supports device mapping, the resulting Linux serial device can then be mapped to a container; the Codex sandbox also needs explicitly scoped device access. Hotplug and reset behavior require tests. The installed `wslc 3.0.3.0 run --help` does not list a `--device` option, so do not assume Docker device flags work with wslc or claim direct COM4 mapping is supported.
- **Windows serial bridge:** Espressif documents RFC2217 for container-to-host serial access. This keeps the USB device on Windows and exposes a selected port through a serial service. Host/container routing and access restrictions require verification. Our current `tools/device.py` uses `serial.Serial`, not `serial_for_url`, so this project's serial helper would need adaptation and DTR/RTS/reset tests. Do not expose a general host command runner. A serial bridge grants control of the attached board; it does not enforce a firmware/BMS command allowlist.
- **Keep flashing on Windows:** Initially validate agent builds in the container while preserving the working native flash/serial workflow. Add USB or bridge access only after builds and the Linux sandbox both pass.

No environment migration, installation, container launch, serial bridge, or USB reassignment has been performed during this alternatives discussion.

## Persistent build container accessed through SSH

The user proposed keeping Codex, file edits, and flashing on Windows while a long-lived ESP-IDF container accepts compilation requests through a project-specific SSH key. This is a reasonable architecture to evaluate without giving the Windows agent Full Access or container-runtime control. Experimental launcher implementation was added on 2026-10-22 as described below; actual runtime startup and sandbox-to-SSH connectivity remain unverified.

Proposed flow: the user starts/stops the pinned SDK container from the normal terminal; it mounts the Windows project at `/project`. The sandboxed Windows agent invokes SSH to a deliberately permitted local endpoint. A container build account runs a fixed wrapper that initializes the ESP-IDF environment and executes the existing `tools/container_build.py`. Build output streams back through SSH, and artifacts appear in the same Windows-visible build directory. The Windows agent then inspects artifacts and uses the existing native flash/serial helper. USB forwarding and a Linux Codex installation are unnecessary for this design.

Use a dedicated unprivileged build account, a project-only client key, a pinned server host key, no password login or sudo, and no container-runtime socket or extra host mounts. Publish the service on host loopback only if the chosen runtime supports that mapping; otherwise evaluate and explicitly restrict its actual exposure before use. A key is only an identity credential, not a command restriction. The [OpenSSH manual](https://man.openbsd.org/sshd.8) documents `restrict` plus a forced command to disable SSH forwarding/PTY features and run a predefined operation. Keep the server's authorization policy and wrapper outside project-editable files. Serialize builds to avoid competing writes to the shared build directory.

Compiling executes project-controlled build scripts. Therefore the container's account, mounts, privileges, and network remain the effective boundary even with a forced SSH command. Do not describe the SSH wrapper as preventing arbitrary code execution within that build account's container scope.

The Windows OpenSSH client is present (`OpenSSH_for_Windows_9.5p2`). However, this agent currently has restricted networking. The project key alone does not allow connections: the selected execution policy must explicitly authorize the SSH transport and key-file reads. The [Codex permissions documentation](https://learn.chatgpt.com/docs/permissions) describes scoped network policies and explicit local-target allowances; domain restrictions require an active enforcing proxy. OpenSSH transport/proxy integration and Windows enforcement must be tested rather than assuming an allowlist automatically proxies SSH or that general network enablement is endpoint-limited.

First establish approved sandbox-to-endpoint connectivity and harmless authenticated command execution. Only then run a coordinated real compilation and verify logs, exit status, and image identity. No project SSH key, server, container, policy change, or connection attempt was created during the design discussion.

## SSH builder experiment scripts, 2026-10-22

The user authorized creating the launcher and chose to keep the dedicated client key inside the ignored repository tools directory. `tools/build-container.ps1` delegates to `tools/ssh_builder.py` using the existing isolated host Python installation. The server recipe is confined to `tools/ssh-builder/`; its build context excludes unrelated files and contains no credentials.

From the normal user's PowerShell in this project:

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File ./tools/build-container.ps1
```

The default action is `Start`. It checks runtime access first, generates the project identity if missing, builds a derivative of the exact SDK image in `tools/idf-image.lock.json`, and launches a detached container that persists until stopped. The first image build needs package-repository access to install OpenSSH and small server utilities. The SDK is pinned; these additional distribution packages are not individually version-locked. Later starts reuse the existing container. It does not compile firmware automatically.

The container name is `batdog-builder-<12-character-checkout-id>`; the ID is derived from the absolute checkout path. Its persistent host-key volume is `<container-name>-hostkeys`. The default host endpoint is `127.0.0.1:2222`; use `-Port 2223` on the first Start if needed. The launcher requests explicit loopback publication, verifies the binding reported by `wslc inspect`, and stops the container if the binding cannot be verified. It never retries using an all-interface listener. This runtime's host-IP publication and inspect representation still need a real user-run test.

Key locations, all beneath the already ignored `.tools/ssh-builder/`:

| Location | Purpose | Container access |
| --- | --- | --- |
| `private/client_ed25519` | Dedicated, unencrypted automation identity | Host-only by design |
| `private/client_ed25519.pub` | Original public file generated by OpenSSH | Hidden with the rest of `.tools` |
| `public/client_ed25519.pub` | Normalized public key used for authorization | Separate read-only mount |
| `known_hosts` | Pinned server public identity | Host-only by design |
| `container.json`, `container.cid` | Container identity/configuration bookkeeping | Host-only by design |

The whole project is mounted at `/project`, with an empty read-only tmpfs masking `/project/.tools`. The server verifies this mask before starting SSH. Thus the normal source mount does not expose the client private key or the Windows virtual environment. The server host private key is generated on first startup in its named Linux volume; it is not baked into the image or copied into Git. The launcher obtains only the server's public key through the trusted container-runtime channel and writes `known_hosts`. It refuses silent changes to an existing pin.

Git-ignore is confirmed for the entire client state directory; it does not encrypt those files or remove a key that somebody deliberately force-adds. This key is dedicated to the builder, uses no passphrase for unattended invocation, and does not grant access to personal SSH accounts. The script does not modify Windows ACLs, SSH-agent services, personal SSH configuration, firewall rules, or Codex settings. Windows OpenSSH key ownership/read access must still pass when invoked from the actual agent account.

After Start completes, test without compiling or flashing:

```powershell
./tools/build-container.ps1 -Action Probe
```

Expected output includes `BATDOG_BUILDER_OK`, `builder`, and the pinned ESP-IDF version. Run the probe in the normal terminal first, then have the Windows agent run the same action. `Probe` and `Build` invoke only `ssh.exe`; they do not call wslc or need container-runtime credentials. A successful user-terminal probe does not establish agent access. Existing network restrictions may deny the agent connection; do not escalate or silently broaden permissions. SSH reads only the dedicated identity and pinned host-key file, disables personal SSH config and agent identities, and refuses interactive password/host-key prompts.

Once the agent probe works and compilation is coordinated with the main development task:

```powershell
./tools/build-container.ps1 -Action Build
```

The forced server command accepts only exact `probe` or `build` strings. SSH forwarding, terminal allocation, root/password login, and user startup hooks are disabled. The build runs as `builder`, initializes the SDK environment, and uses a kernel lock to reject overlapping SSH builds. The existing manual build wrapper does not share this lock, so do not run it concurrently. Build stdout/stderr stream to the client and replace `build/ttgo-t8/build-ssh.log`; SSH failures remain failures even when old firmware artifacts exist. Build success also requires Windows-visible `flasher_args.json`. No action flashes or accesses COM4. Continue checking generated firmware identity before flashing.

Lifecycle actions, run in the normal terminal:

```powershell
./tools/build-container.ps1 -Action Status
./tools/build-container.ps1 -Action Stop
./tools/build-container.ps1                    # Restarts the saved container
./tools/build-container.ps1 -Action Remove     # Stops/removes only the recorded container
```

`Remove` preserves client keys, the host-key volume, images, and build files. After server recipe, port, SDK lock, or checkout-path changes, remove the old container and start again; the launcher refuses to reuse incompatible settings. Do not delete `known_hosts` to suppress an unexplained host-identity change. For startup failures use `wslc logs <container-name>` and preserve the exact error. A runtime that rejects loopback publication or the `.tools` mask needs investigation rather than a broader fallback.

Local validation: 39 host tests passed, including 12 SSH-builder tests covering service-denial handling, key reuse, host-key changes, listener restrictions, SSH command injection rejection, native OpenSSH argument parsing with spaces, disposable test-key generation, and failed-build logging with stale artifacts. PowerShell and shell syntax checks passed; Git-ignore checks passed. Disposable test keys lived only in temporary ignored build directories and were removed. No project identity or container was created, no real SSH connection or firmware build was made, and no COM port was touched. End-to-end startup and network access are pending the user's normal-terminal Start.

First user-run Start reached container creation, then failed loopback verification and stopped the container. The initial checker expected Docker-style `NetworkSettings.Ports` or `HostConfig.PortBindings`. The user's stopped-container capture in ignored `.tools/ssh-builder/inspect.json` shows that WSLC 3.0.3 instead reports top-level `Ports`, with the correct `HostIp: 127.0.0.1` and `HostPort: 2222`. This was a checker compatibility bug, not evidence of an unsafe mapping. Added support for top-level `Ports` while checking all reported representations for conflicting/wildcard bindings; new regression tests cover the captured format and conflicting metadata. Start now saves inspect metadata automatically for diagnosis. Only host-side Python/tests changed, so rerun the same Start command to reuse the saved container and client identity; no server-image rebuild or container removal is needed. No agent-side SSH access or successful SDK probe has been established yet.

### User SSH probe passed; legacy agent cannot read client identity

After the inspection fix, the user reported a successful normal-terminal probe:

```text
BATDOG_BUILDER_OK
builder
ESP-IDF v5.5.6
Authenticated SSH probe passed; no firmware build or flash was started.
```

The agent then invoked the same Python probe from its existing sandbox. SSH reached authentication, but returned exit 255 with `Load key ".../.tools/ssh-builder/private/client_ed25519": Permission denied`, followed by `Permission denied (publickey)`. Thus local TCP/SSH connectivity works in this tested context; the observed failure is client-key access. `whoami` still reports `at-hp23\codexsandboxoffline`. A read-only `Get-Acl` attempt on that key was also denied; no ACL, owner, file contents, network policy, or key was changed. Do not regenerate the key as though the normal-terminal identity were broken.

Requested the following normal-user one-command probe to test SSH under supported MXC isolation, which does not use the legacy dedicated sandbox accounts. This retains the workspace profile and managed requirements and does not change the saved sandbox selection. Unlike the earlier MXC+wslc test, this invokes only the Windows SSH client against the already-running build service:

```powershell
codex -c windows.sandbox=mxc sandbox --include-managed-config --permission-profile :workspace -- powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File ./tools/build-container.ps1 -Action Probe
$LASTEXITCODE
```

The user reported that this MXC probe fails before authentication with `ssh: connect to host 127.0.0.1 port 2222: Permission denied` (outer exit 1; SSH exit 255). Thus switching to MXC alone does not establish the SSH route with the tested workspace profile. This differs from the legacy agent, which already reaches SSH authentication but cannot open the normal user's private key. No saved sandbox/network settings, ACLs, or Windows services were changed.

### Separate project identity for the legacy sandbox account

To use the empirically working legacy TCP path without sharing private-key access across Windows accounts, added `PrepareAgent` and `AuthorizeAgent` actions. Each account's agent key name includes a hash of the actual `whoami` identity, rather than trusting inherited `USERNAME`. The agent generates its own private key using Windows OpenSSH in `.tools/ssh-builder/private/agent_ed25519_<account-id>`; its public counterpart goes in `public/`. The original `client_ed25519` remains the normal user's identity. Both are dedicated to this project's restricted container account.

The agent successfully prepared its key for `at-hp23\codexsandboxoffline`. Its pending public file is `.tools/ssh-builder/public/agent_ed25519_802798650965.pub`; no private-key contents were printed or copied. Preparation invokes only `whoami` and `ssh-keygen` and does not contact the container. The direct PowerShell invocation was blocked by this agent shell's script-signing policy, so it used the existing Python entry point instead; no execution policy was changed.

The normal user must now run:

```powershell
./tools/build-container.ps1 -Action AuthorizeAgent
```

This action uses the user's existing wslc access to install the validated public key alongside the original user's public key in the running container's root-owned `authorized_keys`. It neither reads the agent private key nor changes Windows file ownership/ACLs. The fixed SSH command and forwarding restrictions remain in force. No container image rebuild or restart is needed. Successful explicit authorization is recorded in ignored `authorized-agent.json`; later user-run Start reapplies that already-approved public key after a container restart. Newly prepared requests are not implicitly approved by Start.

The client first attempts its original private key; if the current account cannot read it, it selects that account's prepared agent identity. If no such identity exists, it reports the preparation step rather than trying personal keys or changing permissions. A user-terminal `Probe` continues to use the original identity. Agent-side `Probe` must be retested after authorization. No compilation or flashing has been initiated.

Seventeen SSH-builder tests pass after this change, including separate identities, private-key selection, public-only authorization, and path validation.

### Agent-side SSH and SDK access verified

The user ran AuthorizeAgent successfully, retaining their original key. The agent then ran `.tools/venv/Scripts/python.exe tools/ssh_builder.py probe` directly from its existing restricted Windows shell. It completed with exit 0 and returned:

```text
BATDOG_BUILDER_OK
builder
ESP-IDF v5.5.6
Authenticated SSH probe passed; no firmware build or flash was started.
```

**The agent now has verified authenticated SSH access to the dedicated ESP-IDF build container.** It uses the prepared key owned by `codexsandboxoffline`; the normal user retains their own key. Direct agent access to wslc remains unavailable and is unnecessary for this SSH path. No Full Access setting, persistent sandbox/network change, host ACL/ownership change, Windows service change, or host restart was required. No private key was copied between accounts or into the container.

The `Build` action is implemented and locally tested for logging/failure handling, but a real firmware compilation over SSH has not yet been run. Coordinate it with the main battery-development task because it replaces shared `build/ttgo-t8` artifacts. No COM port was accessed and no firmware was flashed during this investigation. Both the host recipe and the source mount remain the existing working v5.5.6 setup; the successful probe verifies SDK initialization, not a completed compile/link or fresh firmware image.
