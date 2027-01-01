# Batdog

Born of wartime blackouts in Ukraine, Batdog keeps a stubborn little vigil over the grains of remaining power. The darkness is persistent, but so is he. Every remaining watt-hour deserves a guardian.

<img src="docs/design/mascot.png" alt="Batdog mascot" width="400">

Batdog checks your Redodo batteries over Bluetooth and serves a dashboard on your home Wi-Fi. Open it on a phone or laptop to see how much charge is left, which batteries are supplying power and how long they might last. The ESP32 keeps checking even when you close the browser.

<img src="docs/design/main-page.png" alt="Battery dashboard with charge levels, current and time estimates" width="400">

Tap a battery for its 24-hour charge chart, lowest recorded charge, power and detailed readings.

<img src="docs/design/detail-page.png" alt="Battery details with charge history and electrical readings" width="400">

## Try it without a board

With Node.js 24 or newer, run this from the repository root.

```sh
node tools/dev_server.mjs
```

Open [the demo](http://127.0.0.1:8080/) and choose **+ Add**. Add **Demo Load** and **Demo Charge** to see one pack discharging and the other charging. Reloading keeps your list. Stopping the simulator with **Ctrl+C** resets it. The [preview guide](docs/UI_DEV.md) covers phone access and simulated read failures.

## Use your own batteries

**Tested hardware** includes the TTGO T8 v1.8 (original ESP32 - Xtensa 32-bit LX6, dual-core, 4 MB flash, 520 KB SRAM) and Redodo 12.8 V RG24 Bluetooth LiFePO₄ batteries in 50 Ah and 100 Ah sizes. Batdog remembers up to ten packs and reads them without changing battery settings.

1. [Set up the T8 over USB](docs/SETUP.md) from Windows and connect it to your 2.4 GHz Wi-Fi. If you want [updates over Wi-Fi](docs/OTA.md), enable them while USB is connected. After setup the board only needs power.
2. Open [batdog.local](http://batdog.local/) or the board’s IP address on the same network. The dashboard has no login, so use a trusted LAN.
3. Disconnect the Redodo app from the pack. Choose **+ Add**, select **Add** beside your battery, give it a name and save.

Checks run every five minutes by default. Open **Settings** to change the interval or turn automatic checks off. Choose **Refresh** to request a reading now. If a check fails, the card keeps the last good reading and shows its age and the error.

## Guides

- [Understand readings and set battery capacity](docs/ANALYTICS.md)
- [Build, test and troubleshoot](docs/DEVELOPMENT.md)
- [Explore the firmware architecture](docs/ARCHITECTURE.md) and [battery protocol](docs/PROTOCOL.md)
- [Use the dashboard API](docs/API.md)
- [See what changed](CHANGELOG.md) · [See what’s planned](ROADMAP.md)
