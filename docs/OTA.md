# Authenticated updates on the T8

Firmware 0.4.0 adds a separate HTTPS service on port 443 for authenticated application updates and diagnostics. The existing HTTP monitor stays login-free. Both USB and Wi-Fi deployment remain supported. The application image contains the web UI, so one upload updates both.

## First installation and private setup

Install the 0.4.0 baseline once through USB using the existing build/flash workflow. This also installs the rollback-enabled bootloader. Normal USB flashing preserves the Wi-Fi settings and battery registry; do not erase the entire flash.

From the repository root in an interactive Windows terminal:

```powershell
./.tools/venv/Scripts/python.exe tools/ota.py setup --port COM4
```

Enter and repeat an administrator password of 12–128 UTF-8 bytes at the hidden prompts. No password is accepted through arguments or saved to a file. Setup creates a unique P-256 certificate/key, sends the identity privately over USB, verifies the public certificate read back from the device, and reboots. There is no shared/default password. HTTPS is disabled until setup succeeds.

The device stores its TLS private key, random salt and a password verifier in a versioned NVS blob. The host derives a 32-byte bearer credential using PBKDF2-HMAC-SHA256 with 100,000 iterations; the device stores only its SHA-256 hash. The password itself is never sent to the device. USB setup has no raw serial transcript and writes no private key file. Immutable Python objects cannot promise forensic erasure from process memory. NVS remains unencrypted against physical flash extraction, consistent with Wi-Fi configuration storage.

Only the public certificate, salt and iteration count are saved under ignored `.tools/ota/device.json`. Keep that public trust file when moving the uploader to another computer, or re-export it over USB:

```powershell
./.tools/venv/Scripts/python.exe tools/ota.py trust --port COM4
```

Use `--trust <path>` on setup/trust/status/upload to manage separate devices. A new setup intentionally rotates the certificate and password verifier; copy/re-export the new pin for other uploaders.

## Build and upload

```powershell
./.tools/venv/Scripts/python.exe tools/ssh_builder.py build
./.tools/venv/Scripts/python.exe tools/ota.py status --url https://<device-ip>
./.tools/venv/Scripts/python.exe tools/ota.py upload --url https://<device-ip>
```

The default image is `build/ttgo-t8/batdog.bin`; use `--image <application.bin>` to select another successful build. Never upload a merged flash image, bootloader, partition table, or a pre-OTA release. Upload/status prompt for the password privately on every invocation. No proxy, external server, browser certificate exception, internet access, or USB connection is needed for a normal Wi-Fi update. The helper compares the exact DER certificate enrolled over USB **before sending any HTTP headers or credentials**. It does not use CA, hostname or wall-clock expiry validation; the USB pin is the device identity, even if DHCP changes its address. There is no insecure or pin-bypass option.

The helper validates the application target/project/version, length, segment checksum and SHA-256 before contacting the device. It checks a confirmed T8 boot, streams the image over TLS, and waits up to 60 seconds for the other application slot to report the expected version/image digest and successful boot confirmation. The command shows transfer percentage and bytes sent, image-validation status, and elapsed wait messages during restart/boot confirmation. Progress goes to stderr; the final JSON result remains on stdout. A terminal updates transfer progress on one line; redirected output uses occasional plain lines. Reaching 100% means the image bytes were sent; deployment succeeds only after the new boot is confirmed. An upload acknowledgement alone is not reported as deployment success. If connection is interrupted around acknowledgement, check status: the device may have accepted the image and rebooted.

The agent's current LAN socket restriction still prevents direct uploads. Run the upload command in your normal terminal. The restricted SSH builder is used for compiling only; it is not a LAN proxy. USB deployment and serial diagnostics remain available to the agent while the board is attached.

## Update behavior and recovery

- Only `/ota/status` (GET) and `/ota/upload` (POST) are registered on HTTPS. Both require the derived bearer credential. Credentials are checked before firmware body reads. Failed authentication is rate-limited; five failures produce a 30-second cooldown. Never put the bearer credential in a shell command or log.
- Firmware streams through a 1 KiB buffer into the inactive application slot. It checks the ESP32/Batdog image prefix before beginning flash writes, bounds size to the slot, enforces a 120-second upload deadline with three-second receive/send timeouts, checks the full transmitted SHA-256, and invokes SDK image validation before changing the boot selection. Partial/invalid images leave the current boot selection intact.
- One TLS client is allowed. An active BLE operation causes an upload to return HTTP 409; retry after it finishes. During an accepted upload the existing worker admission flag is reserved, so queued/manual BLE operations cannot start. Failure releases it; success holds it until reboot. Cached HTTP monitoring remains available, but readings pause during deployment.
- At startup, firmware checks local BLE/Wi-Fi subsystem, registry, HTTP and OTA initialization. After five seconds it confirms a healthy image. No connected battery, DHCP response or internet access is required. A failed local startup rolls back; a crash/hang before confirmation is covered by rollback and a 15-second task watchdog. The initial USB baseline is also explicitly marked valid. This checks startup health, not every possible later UI/BLE regression.
- Application updates preserve Wi-Fi, registry and OTA identity. Avoid incompatible configuration migrations that would break rollback. Flash layout and bootloader changes continue through USB.

Inspect status without network access:

```powershell
./.tools/venv/Scripts/python.exe tools/ota.py serial-status --port COM4
```

It reports version, running partition/image digest, boot confirmation, OTA readiness, reboot/update state, uptime, reset reason, free/minimum heap and largest free block. It contains no passwords, private keys or battery identities.

Forgotten password or damaged trust file: rerun `setup` through USB. To remove only the OTA identity and disable HTTPS updates:

```powershell
./.tools/venv/Scripts/python.exe tools/ota.py forget --port COM4
```

This reboots without erasing Wi-Fi or batteries. The previous local public trust file can remain, but will no longer authenticate a newly set up device. If the application cannot boot or serve updates, recover with the existing USB flash helper.

## Verification

Host checks: `./.tools/venv/Scripts/python.exe -m unittest discover -s tests`. The container build also runs the existing native suites, OTA policy tests and the actual OTA handlers against SDK seams. The latter cover authentication before body reads, fragmented uploads, inactive-slot selection, BLE exclusion, failed writes/truncated/hash-invalid images, SDK validation failure, startup confirmation and rollback selection. Host TLS tests use a synthetic local server; they do not establish device TLS memory use or physical rollback.

The user supplied a passing real-device HTTPS upload result: firmware 0.4.0 booted in `ota_1`, matched the expected image digest, and confirmed startup. Its reported free/minimum heap was 52,012/46,672 bytes. Evidence is recorded in ignored `build/ttgo-t8/ota-user-upload-20261210.json`. This establishes the upload/boot path; physical interrupted-update/rollback and concurrent TLS/BLE memory acceptance remain unverified. See `RESUME.md` for the current checkpoint.
