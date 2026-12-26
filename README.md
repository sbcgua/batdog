# Batdog

Born of wartime blackouts in Ukraine, Batdog keeps a stubborn little vigil over the grains of remaining power. The darkness is persistent, but so is he. Every remaining watt-hour deserves a guardian.

<img src="docs/design/mascot.png" alt="batdog mascot" width="400">

Check your Redodo batteries from a phone or laptop. Batdog reads each pack over Bluetooth and serves a dashboard on your home Wi-Fi (or via API). It runs on ESP32 and keeps checking your batteries even when the browser is closed.

<img src="docs/design/main-page.png" alt="batdog mascot" width="400">

At a glance, see which batteries are charging, current, expected time-to-charge/discharge. Tap a card for a 24-hour charge chart, lowest SOC detected and detailed battery attributes.

<img src="docs/design/detail-page.png" alt="batdog mascot" width="400">

## Confirmed supported hardware

Borads:

- TTGO T8 v1.8 — Xtensa 32-bit LX6, dual-core, 4 MB flash, 520 KB SRAM

Battries:

- Redodo 12.8V RG24 Bluetooth (LiFePo4)

## Try it without a board

With Node.js 24 or newer, run this from the repository root.

```sh
node tools/dev_server.mjs
```

Open [the demo](http://127.0.0.1:8080/) and choose **+ Add**. Try adding **Demo Load** and **Demo Charge** to see the two side by side. Reloading keeps your list. Stopping the simulator with **Ctrl+C** resets it. The [preview guide](docs/UI_DEV.md) covers phone access and simulated read failures.

## Use your own batteries

Batdog was developed for Redodo 12.8 V RG24 Bluetooth packs. It remembers up to ten batteries and reads telemetry without changing battery settings.

1. [Set up the ESP over USB](docs/SETUP.md) using a Windows computer (Linux was not tested) and update via a 2.4 GHz Wi-Fi network (OTA). After setup, the board only needs power.
2. Open [batdog.local](http://batdog.local/) (if your router supports mDNS) or the board’s IP address on the same network. The dashboard has no login, so use a trusted LAN.
3. Disconnect the Redodo app from the pack, choose **"+ Add"**, and give the battery a name.

Checks run every five minutes by default. Open **Settings** to change the interval or turn automatic checks off. **Refresh** requests a reading right away. If a check fails, the card keeps the last good reading and shows its age and the error.

## Guides

- [Set up the ESP over USB](docs/SETUP.md)
- [Understand readings and set battery capacity](docs/ANALYTICS.md)
- [Update firmware over Wi-Fi](docs/OTA.md)
- [Build, test and troubleshoot](docs/DEVELOPMENT.md)
- [Understand the firmware architecture](docs/ARCHITECTURE.md)
- [Use the dashboard API](docs/API.md)
- [See what changed](CHANGELOG.md) · [See what’s planned](ROADMAP.md)
