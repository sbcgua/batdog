# Batdog

Planned ESP32 firmware for monitoring Redodo 12.8 V, 100 Ah RG24 Bluetooth batteries through a local web interface.

The project is in design discussion. No firmware has been built or flashed, and battery compatibility has not yet been tested.

The first usable version is intended to provide a battery overview with state of charge, manual refresh, battery discovery and registration, and a detail view of supported telemetry. Wi-Fi setup will use USB serial, and the monitor will be accessible without a login on the trusted LAN. OTA updates, periodic monitoring, and MQTT publishing are separate later phases.

The design targets up to ten registered batteries (at least five required), with a responsive interface for iPhone and laptop browsers. Bluetooth names will be discovered during the initial ESP32 BLE test; the Redodo phone app does not need to display them.

- [Design and implementation plan (draft)](docs/PLAN.md)
- [Research and architecture notes](docs/NOTES.md)

The selected firmware stack is C++/ESP-IDF. Builds will use a pinned ESP-IDF container with isolated Windows USB tools for flashing and debugging. WSL/wslc 3.0.3.0 is installed and the user verified a container in their normal terminal. Container execution from the agent's restricted shell is still unresolved; ESP-IDF builds and artifact access have not yet been tested. Docker Desktop is excluded.

After one-time USB Wi-Fi setup, the intended deployment runs from a standalone 5 V supply. Credentials persist across reboots, and the device reconnects and starts its web monitor without a computer or USB data connection.

Initial development hardware is a TTGO T8 v1.8, reported and enumerated on COM4. Get core monitoring working there before rolling out to the M5Stack Stamp Pico v1.0. The user has the Pico's USB-to-TTL programmer.

Setup, flashing, serial debugging, battery connection, and update instructions will be added as each stage is validated on hardware.
