# Batdog

<img align="right" src="docs/design/favicon-options/b1-winged-puppy.png" width="104" alt="">

Check your Redodo batteries from a phone or laptop. Batdog reads each pack over Bluetooth and serves a dashboard on your home Wi-Fi. It runs on a TTGO T8 (ESP32) and keeps checking your batteries even when the browser is closed.

At a glance, see which batteries are charging, which are supplying power and when each was last read. Tap a card for cell voltages, a 24-hour charge chart and an estimate of how long it will take to fill or empty at the recent rate.

## Try it without a board

With Node.js 24 or newer, run this from the repository root.

```sh
node tools/dev_server.mjs
```

Open [the demo](http://127.0.0.1:8080/) and choose **+ Add**. Try adding **Demo Load** and **Demo Charge** to see the two side by side. Reloading keeps your list. Stopping the simulator with **Ctrl+C** resets it. The [preview guide](docs/UI_DEV.md) covers phone access and simulated read failures.

## Use your own batteries

Batdog was developed for Redodo 12.8 V RG24 Bluetooth packs. It remembers up to ten batteries and reads telemetry without changing battery settings.

1. [Set up the T8 over USB](docs/SETUP.md) using a Windows computer and a 2.4 GHz Wi-Fi network. After setup, the board only needs power.
2. Open [batdog.local](http://batdog.local/) or the board’s IP address on the same network. The dashboard has no login, so use a trusted LAN.
3. Disconnect the Redodo app from the pack, choose **+ Add**, and give the battery a name. Batdog checks the reading before saving it.

Checks run every five minutes by default. Open **Settings** to change the interval or turn automatic checks off. **Refresh** requests a reading right away. If a check fails, the card keeps the last good reading and shows its age and the error.

## Guides

- [Understand readings and set battery capacity](docs/ANALYTICS.md)
- [Update firmware over Wi-Fi](docs/OTA.md)
- [Build, test and troubleshoot](docs/DEVELOPMENT.md)
- [See what changed](CHANGELOG.md) · [See what’s planned](ROADMAP.md)
