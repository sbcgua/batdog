# Before adding another board

Batdog currently supports the TTGO T8 with the original ESP32. Use this checklist
when evaluating an M5Stamp C3 or another board in Phase 4. Keep the T8 build
and its recovery path available throughout the port.

## Identify the hardware and build

1. Verify the exact module revision, physical flash, console wiring, USB interface
   and download/reset procedure. Test recovery on a development board first.
2. Give each board its own identity, output directory, generated SDK configuration,
   build cache and OTA trust file. The [toolchain](../tools/toolchain.json)
   supplies the target to CI and the one-shot build. The
   [SSH container](../tools/ssh-builder/run-command.sh) exports `esp32`.
   Review [SDK defaults](../sdkconfig.defaults) and the [dependency lock](../dependencies.lock)
   together. The [builder](../tools/container_build.py) checks the generated project
   and flash plan against the selected target.
3. The [T8 console](../main/main.cpp) waits for ROM output on UART0, keeps the
   default pins and installs a 115200 8N1 driver. Check that boot logs, command
   input, replies and transmit drain use the intended interface. Test reset on
   port open, DTR/RTS, port re-enumeration and serial reopen in the
   [USB helper](../tools/device.py). Console speed and flash speed are independent.

## Keep installation and updates compatible

- T8 uses DIO at 40 MHz with 4 MiB configured and at least 4 MiB physical flash.
  [USB installation](SETUP.md#flash-over-usb) writes the bootloader, partition
  table, initial OTA selection and application using generated offsets. Verify
  those offsets and NVS preservation before installing a different layout.
- The [T8 table](../partitions.csv) has two `0x1e0000` application slots at
  `0x20000` and `0x200000`. Keep rollback enabled. [OTA](OTA.md#how-updates-work)
  replaces only the application. Never use a T8 application to migrate a board
  to a different chip, bootloader or partition table.
- The [firmware](../main/ota_policy.hpp) and [host](../tools/ota.py) independently
  require ESP32 chip ID 0 and project `batdog`. The board name in status identifies
  the running build. The image checks cannot distinguish two incompatible boards
  using the same chip and project. Define an image identity rule before supporting
  such variants. Test rejection in both directions for every new target.
- Check the [saved formats](ARCHITECTURE.md#what-survives-a-restart) on both
  toolchains. Exercise upgrade and rollback with synthetic registry, capacity,
  interval, Wi-Fi, network and OTA data. Keep real credentials and keys private.

## Revalidate the runtime

Review controller-specific SDK settings, task scheduling on a single core and
incoming [ATT MTU negotiation](PROTOCOL.md#discovery-and-gatt-exchange).
Measure static RAM, task headroom, heap and largest block under concurrent
BLE, HTTP and HTTPS load without relying on PSRAM. Repeat the
[acceptance checks](DEVELOPMENT.md#t8-acceptance-after-an-update) and extended
monitoring on each board. Record physical results separately from simulations.
