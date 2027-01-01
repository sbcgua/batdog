# Update Batdog over Wi-Fi

An over-the-air (OTA) update replaces the application and embedded web interface together. Your Wi-Fi settings, saved batteries, monitoring interval and OTA identity survive the update. The restart clears readings and analytics.

If you already set up OTA, go straight to [upload an update](#upload-an-update). For a new T8 or a board running firmware older than 0.4.0, follow the [USB installation guide](SETUP.md) first. USB installation writes the rollback-enabled bootloader and partition table.

## Set up OTA once

Connect the T8 over USB and close any serial monitor. In an interactive PowerShell terminal at the repository root, substitute the actual port for `COM4`.

```powershell
./.tools/venv/Scripts/python.exe tools/ota.py setup --port COM4
```

Enter and repeat an administrator password of 12–128 UTF-8 bytes at the hidden prompts. The helper creates a device certificate and key, provisions them over USB, verifies the certificate read back from the board and reboots it. HTTPS stays disabled until setup succeeds.

Keep the generated `.tools/ota/device.json`. It holds the public certificate pin, salt and iteration count. Git ignores it. For multiple boards, pass a different `--trust <path>` to each board's `setup`, `trust`, `status` and `upload` commands.

**Running setup again changes the device identity.** If you only need another copy of the trust file, use [USB recovery](#usb-recovery).

## Upload an update

[Build the firmware](SETUP.md#install-the-tools-and-build) and check that the build succeeded. Replace `<device-ip>` with the T8's current address. `status` is optional. You can run `upload` directly because it checks the running device before sending the image.

```powershell
./.tools/venv/Scripts/python.exe tools/ota.py status --url https://<device-ip>
./.tools/venv/Scripts/python.exe tools/ota.py upload --url https://<device-ip>
```

Each command checks the device certificate against the selected trust file **before asking for the administrator password**. If you run both, each prompts separately. The helper closes that TLS connection while you type, freeing the T8’s single HTTPS slot. It checks the certificate again on every authenticated connection. The initial check sends no HTTP request and needs no dashboard access.

The default image is `build/ttgo-t8/batdog.bin`. To select another application build, pass `--image <application.bin>`. Use USB for bootloader or partition changes. A merged flash image cannot be used for OTA.

`status` prints the running image, OTA state, uptime, heap and reset reason. For task stack headroom and dashboard response measurements, use [USB `serial-status`](#usb-recovery) or the [read-only recorder](DEVELOPMENT.md#read-only-hardware-run). The HTTPS endpoint includes these extra fields, but the CLI prints a summary.

**Wait for “New firmware boot confirmed.”** At 100% the transfer is complete. The device still has to validate the image and restart. The helper requires a confirmed `ttgo-t8` boot in `ota_0` or `ota_1` before sending the image. It waits up to 60 seconds for the same board to report the opposite slot, expected version and image digest, and `boot_confirmed: true`. Progress goes to stderr. The JSON report and final PASS message go to stdout.

## Troubleshooting

| Symptom | What to do |
| --- | --- |
| No password prompt and the OTA service is unreachable | Check the address, Wi-Fi and HTTPS enrollment. Stop any active recorder before retrying. |
| HTTP 409 | Wait for any Bluetooth read or scan to finish. Check `status` for an unconfirmed boot or pending restart before retrying. |
| HTTP 401 or 429 | Check the administrator password and device selection. After five failed authentication attempts, wait 30 seconds. |
| Connection interrupted or confirmation timed out | Run `status` again and check the running version, partition, digest and `boot_confirmed`. The device may already have accepted the image. |
| Certificate mismatch | Verify the address and that `--trust` selects the right device. If the board was re-enrolled, obtain the new public pin over USB. |
| Device unavailable after restart | Check its address and use USB diagnostics below. If the application cannot boot or accept updates, recover with [USB installation](SETUP.md). |

## USB recovery

Use these commands separately according to the problem. Replace `COM4` with the board's port.

| Goal | Command |
| --- | --- |
| Inspect startup, partition, heap, stacks, dashboard response metrics and OTA state | `./.tools/venv/Scripts/python.exe tools/ota.py serial-status --port COM4` |
| Replace a lost trust file or set up another computer | `./.tools/venv/Scripts/python.exe tools/ota.py trust --port COM4` |
| Reset a forgotten password and rotate the certificate | `./.tools/venv/Scripts/python.exe tools/ota.py setup --port COM4` |
| Disable OTA and reboot, preserving Wi-Fi and battery registrations | `./.tools/venv/Scripts/python.exe tools/ota.py forget --port COM4` |

## How updates work

- **Device identity.** The [host helper](../tools/ota.py) compares the exact USB-enrolled certificate before sending HTTP headers. The certificate pin identifies the device even if its IP changes. Setup uses a unique P-256 key and a salt. The helper derives a bearer credential with PBKDF2-HMAC-SHA256 and 100,000 iterations. The device stores its SHA-256 verifier and TLS identity in unencrypted NVS. Keep physical access in mind. The helper saves neither a password nor a private key file. Keep credentials out of commands and logs.
- **Separate services.** The monitor uses HTTP on a trusted LAN. The [HTTPS service](../main/ota_service.cpp) on port 443 accepts one TLS client and requires authentication for `GET /ota/status` and `POST /ota/upload`. It checks credentials before reading the image. Cached monitoring stays available while an upload pauses new BLE work.
- **Image validation.** Both validators require an original ESP32 application, project `batdog`, a NUL-terminated three-part version of at least 0.4.0 and an image that fits the slot. The host also checks segment lengths, checksum and appended SHA-256 before connecting. The device checks the prefix before writing, then streams through a 1 KiB buffer to the inactive slot with a 120-second deadline and three-second socket timeouts. It verifies the transmitted digest and SDK image validation before changing the boot selection.
- **Startup confirmation.** Starting five seconds after boot, the firmware checks local initialization of BLE, Wi-Fi, the registry, HTTP and OTA. NimBLE must synchronize and establish a local identity without a cleanup fault. A pending update also needs the enrolled HTTPS service and a started Wi-Fi station. A fresh USB installation can still boot before enrollment.
- **Recovery.** The firmware allows up to 15 seconds from boot for BLE and Wi-Fi to start. If a required check fails, it requests rollback for a pending image. Battery reachability, Wi-Fi association, DHCP, internet access and time synchronization are independent of this decision. A separate 15-second task watchdog covers main-loop stalls.

The [native handler tests](../tests/ota_service_test.cpp) cover interrupted and invalid uploads, failed writes, boot confirmation and rollback selection with simulated SDK calls. The [host tests](../tests/test_ota_tools.py) exercise the uploader against a local TLS server. See the [changelog](../CHANGELOG.md) for deployment history and the [roadmap](../ROADMAP.md) for outstanding physical recovery tests.
