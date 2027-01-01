# Before adding another board

The TTGO T8 with the original ESP32 is the supported board. Use this checklist
to evaluate the M5Stamp C3 in Phase 4. Keep the T8 build and USB recovery path
available throughout the port.

## Identify the hardware and build

1. Identify the exact C3 module revision, flash size, power supply, console
   wiring, USB interface and download/reset procedure. Establish USB recovery
   on a development board first. The [tested T8](VERIFICATION.md#ttgo-t8-hardware)
   has a CP210x bridge and 4 MiB flash. Its PSRAM capacity was never measured.
2. Build the C3 separately for `esp32c3`. Give each board its own identity,
   output directory, generated SDK configuration, build cache and OTA trust
   file. Check both build paths and inspect the generated flash plan.
3. Confirm the console can receive commands and drain replies before a reset.
   Test port open, DTR/RTS, re-enumeration and serial reopen. Verify boot logs
   and tokenized pings. Console speed and flash speed are independent.

### T8 assumptions to review

| Area | Current dependencies |
| --- | --- |
| Board identity | [Firmware name](../main/board.hpp), [USB helper](../tools/device.py) and [toolchain settings](../tools/toolchain.json) each identify the T8. The OTA client imports the USB helper's board and build path. The [HTTP checker](../tools/check_http.py) has its own output path. |
| Build target | [CI](../.github/workflows/ci.yml) and the [one-shot build](../tools/build.ps1) read the toolchain target. The [SSH entry point](../tools/ssh-builder/run-command.sh) exports `esp32`. Review [SDK defaults](../sdkconfig.defaults) and the [dependency lock](../dependencies.lock) together. |
| Generated artifacts | The [builder](../tools/container_build.py) checks both the generated project and flash plan against the selected target. The USB helper independently requires an ESP32 plan with 4 MB flash. |
| Console | [Startup](../main/main.cpp) waits for ROM output on UART0, keeps the default pins and installs a 115200 8N1 driver. Check the target's console and ROM functions before reusing that sequence. |

## Keep installation and updates compatible

- The T8 uses DIO at 40 MHz with 4 MiB configured. [USB installation](SETUP.md#flash-over-usb)
  writes the bootloader, partition table, initial OTA selection and application
  at generated offsets. Check bootloader space, NVS preservation, write offsets
  and physical recovery on each target.
- The [T8 partition table](../partitions.csv) has two `0x1e0000` application slots
  at `0x20000` and `0x200000`. Keep rollback enabled. [OTA](OTA.md#how-updates-work)
  replaces only the application. Use a target-specific USB installation for a
  different chip, bootloader or partition table.
- The [firmware](../main/ota_policy.hpp) and [host](../tools/ota.py) independently
  require ESP32 chip ID 0 and project `batdog`. Verify that both reject images
  for the other target in both directions. The status board name identifies
  the running build. Two incompatible boards sharing a chip and project would
  need another way to distinguish candidate images.
- Exercise upgrade and rollback with synthetic registry, capacity, interval,
  Wi-Fi, network and OTA data. Compare [saved formats](ARCHITECTURE.md#what-survives-a-restart)
  across toolchains, including field offsets and padding. Keep real credentials
  and keys private.

## Revalidate the runtime

Review controller settings, single-core scheduling, incoming [ATT MTU exchange](PROTOCOL.md#discovery-and-gatt-exchange)
and BLE cleanup. Preserve monitoring on standalone power with the browser
closed. If a future board adds a display or buttons, render cached state and
request refreshes through the existing queue. Keep rendering off the BLE worker.

Compare both boards with the same batteries, interval and workload. Use the
[T8 measurements](VERIFICATION.md) as a reference.

- **Build and simulation** — compare image and slot headroom, static RAM,
  persisted layouts, HTTP allocation budgets and simulated failure recovery.
- **Hardware** — measure task stack headroom, heap, largest block and failed
  state builds during ordinary monitoring and concurrent BLE, HTTP and HTTPS.
  Repeat the [acceptance checks](DEVELOPMENT.md#t8-acceptance-after-an-update)
  and extended monitoring on each board without relying on PSRAM.

Document installation and recovery for each validated board. List a board as
supported in the README only after physical acceptance.
