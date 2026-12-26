# Set up Batdog on a TTGO T8

## Install the tools and build

**ESP-IDF and its compiler tools run inside a persistent `wslc` container.** The build uses the [locked ESP-IDF v5.5.6 image](../tools/idf-image.lock.json), so you do not need to install ESP-IDF or its toolchain on Windows. Windows handles USB flashing and serial access directly; no USB forwarding into the container is needed.

Use Windows PowerShell from the repository root. Before running the setup scripts, install WSL with `wslc`, the Windows OpenSSH client (including `ssh` and `ssh-keygen`), and Python 3.10 or newer with pip and venv. The scripts assume these prerequisites are already available in your terminal. You’ll also need a USB data cable and internet access for the first image pull and dependency install. USB commands use an isolated Windows Python environment in `.tools/venv` with [pinned dependencies](../tools/host-requirements.lock.txt).

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File "./tools/setup-host.ps1"
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File "./tools/build-container.ps1"
./.tools/venv/Scripts/python.exe tools/ssh_builder.py probe
./.tools/venv/Scripts/python.exe tools/ssh_builder.py build
```

To select another installed interpreter, append `-Python "<path-to-python.exe>"` to the setup command. The persistent container listens on loopback. See [builder setup, lifecycle, and troubleshooting](WSLC.md) for details.

After a successful build, `build/ttgo-t8/` contains `batdog.bin`, the bootloader, partition table, and `flasher_args.json`. Build and diagnostic logs also go under `build/`.

## Flash over USB

Connect the T8 with a USB data cable and close any serial monitor. List the ports, then set `$port` to the board’s port. `COM4` is an example. Keep this PowerShell window open for Wi-Fi setup.

```powershell
./.tools/venv/Scripts/python.exe tools/device.py ports
$port = "COM4"
./.tools/venv/Scripts/python.exe tools/device.py info --port $port
```

**Before flashing, confirm that the chip is an original ESP32 with at least 4 MB of flash.** The next step replaces the application, bootloader, partition table and OTA selection metadata using the generated flash plan. Normal flashing with [this layout](../partitions.csv) preserves existing Batdog settings and battery registrations.

```powershell
./.tools/venv/Scripts/python.exe tools/device.py flash --port $port
./.tools/venv/Scripts/python.exe tools/device.py smoke --port $port
```

The smoke test reboots the board and checks the serial connection.

If upload is unreliable, try a different data cable or rerun the flash command with `--flash-baud 115200`. If the chip fails to enter download mode, use the board’s BOOT and EN controls. If the port is busy or changes after reconnecting, close other serial clients and list the ports again.

## Configure Wi-Fi over USB

With the board connected, use an interactive terminal and enter your network name and password at the prompts. Password input is hidden. The ESP32 joins 2.4 GHz WPA2/WPA3 Personal networks. The helper accepts a 1–32-byte UTF-8 SSID and an 8–63-byte UTF-8 passphrase or a 64-digit hexadecimal WPA2 PSK.

```powershell
./.tools/venv/Scripts/python.exe tools/wifi.py setup --port $port
./.tools/venv/Scripts/python.exe tools/wifi.py status --port $port
```

The helper sends credentials over USB with no serial transcript. The device saves the network in unencrypted flash configuration and reconnects automatically on restart. If setup times out, check the reported status. The firmware continues retrying with saved credentials. Run setup again to correct or replace them. Use `tools/wifi.py forget --port $port` with the same Python interpreter to remove the saved network.

Open [http://batdog.local/](http://batdog.local/) from the same LAN, or enter the IP printed by `wifi.py status` if the hostname is unavailable. The monitor uses HTTP without a login, so keep it on a trusted LAN. The hostname can be changed using the [USB settings helper](ANALYTICS.md#usb-settings). Local name discovery depends on mDNS multicast reaching your client; see [local URL troubleshooting](ANALYTICS.md#local-url-and-network-time).

## Check network time (NTP)

After Wi-Fi connects, Batdog tries to synchronize its clock with the router’s IPv4 gateway. **The router must provide an NTP service to LAN clients for this default to work.** Batdog does not automatically fall back to a public time server. With the USB cable still connected and any serial monitor closed, inspect the network settings:

```powershell
./.tools/venv/Scripts/python.exe tools/settings.py --port $port status
```

Look for `network.time_synchronized: true`. `ntp_ready` only means the synchronization service has started. If the clock remains unsynchronized, enable the router’s LAN NTP service or choose another reachable NTP server by hostname or IPv4 address. For example, to use a public server:

```powershell
./.tools/venv/Scripts/python.exe tools/settings.py --port $port ntp pool.ntp.org
```

The choice applies immediately and survives restart. Allow time for background synchronization, then run `status` again. To return to the default, run the same command with `ntp router`.

Monitoring works without NTP, but the lowest-SOC observation shows a relative age until synchronization supplies a calendar date. Dates use the browser’s language and time zone; there is no device time-zone setup. Each restart requires a fresh time synchronization. See [local URL and network time](ANALYTICS.md#local-url-and-network-time) for details.

## Add and monitor batteries

1. Disconnect the Redodo app from the battery so Batdog can open its Bluetooth connection. If the phone connects again, temporarily turn off Bluetooth on the phone.
2. Choose **+ Add**, then **Add** beside your pack in the scan results. Give it a name. An optional serial suffix helps you match it with the Redodo app. Batdog checks that it can read the pack before saving it. Look in **Recent activity** if registration fails.
3. Tap the card for details, including voltage and power. Use **Refresh** or **Refresh all** to request new readings. Rename or remove entries from the details view.

Open **Settings**. Under **Automatic checks**, choose an interval from 1 to 60 minutes or **Off**, then save. The default is five minutes. Batdog checks batteries in sequence and schedules the next check after the previous attempt completes. A manual refresh also updates the next due time. Selecting **Off** cancels queued automatic checks and lets active work and manual requests finish. With automatic checks off, opening the page can request a reading when cached data is missing, failed, or older than 30 seconds.

Cards show the age of the last successful reading and, when available, the next check. Details show the latest completed check. During a connection retry, the check stays pending and the previous result remains visible. A failed check keeps the last good reading alongside the error. A reading also becomes stale when its age exceeds the interval plus one minute, or 60 seconds with automatic checks off. The registry and interval survive restarts. Readings and analytics start empty on each boot.

If the dashboard says Bluetooth cleanup is pending, wait for the next automatic check or choose **Refresh all**. If the warning persists, [save the diagnostics](DEVELOPMENT.md#ble-diagnostics-on-hardware) and restart the ESP32. Firmware 0.6.4 and earlier requires a restart after a cleanup fault.

If the saved interval is unreadable, Batdog uses five minutes and shows a warning. Open **Settings**, select the desired interval or **Off**, and press **Save**. You can save five minutes directly. The warning clears after the setting is written successfully.

For access problems or missing readings, see [serial and BLE diagnostics](DEVELOPMENT.md).

## Optional setup before unplugging USB

- [Set up authenticated OTA](OTA.md#set-up-ota-once) if you want future application updates over Wi-Fi. Wi-Fi setup alone does not enable OTA; enrollment requires USB.
- For packs other than the default 100 Ah, [set each battery’s nominal capacity](ANALYTICS.md#usb-settings) for more useful charge estimates. Register the battery first, then use its stable ID from the settings helper’s `status` output.

After setup, the board only needs power to keep monitoring over Wi-Fi and Bluetooth.

## Restart the monitor

From 0.6.5, open **Settings**, choose **Restart device** and confirm. This restarts the ESP32 and clears current readings, history, recent activity and diagnostics. Saved batteries, settings, Wi-Fi and OTA enrollment survive. The page reconnects automatically. With automatic checks off, use **Refresh all** to collect fresh readings.

Wait for any active read, scan or firmware update to finish before retrying a rejected restart. The dashboard has no login. Anyone who can reach it on the LAN can request a restart.
