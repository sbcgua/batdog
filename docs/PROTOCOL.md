# Redodo BLE status protocol

Batdog reads telemetry from Redodo 12.8 V RG24 packs with four cells in series (4S). Its only battery command requests status. It never changes battery settings. The [hardware checks](VERIFICATION.md#battery-protocol) covered four packs, including nominal 50 Ah and 100 Ah models. All four responded without pairing or a PIN. Other profiles and hardware revisions may differ.

## Discovery and GATT exchange

The [BLE worker](../main/battery_ble.cpp) runs an eight-second active scan. It merges advertisements and scan responses by Bluetooth address **and address type**. A device is a candidate if any of these hints matches.

- Advertised service UUID `FFE0`
- Manufacturer ID `0x585A` in the first two manufacturer data bytes, little-endian
- Name starting with `R-12`, `RO-12` or `BDR12`

Reports for the same identity update its existing slot. The latest report supplies RSSI. A nonempty name or a complete manufacturer ID replaces the previous value. Connectability and the FFE0 hint persist for the scan. USB lists up to eight distinct services per device, but FFE0 still counts if it arrives after that list fills.

At 32 entries, a new candidate replaces the first non-candidate in place. Other new reports are dropped. USB lists all retained devices in slot order. The dashboard lists only candidates. Registration requires a connectable candidate and a successful status read. Subsequent refreshes use the saved address and type directly. User-defined Redodo app names did not appear in the observed advertisements or decoded status fields. Batdog stores its own labels separately.

For each read, Batdog opens one connection and discovers the handles again.

1. Find service `FFE0`, notification characteristic `FFE1` and writable characteristic `FFE2`.
2. Enable notifications by writing `01 00` to the client characteristic configuration descriptor (`2902`) of `FFE1`.
3. Write the [status request](../main/redodo_protocol.hpp) `00 00 04 01 13 55 AA 17` to `FFE2`. Prefer a write with response. Use a write without response when that is the only supported mode.
4. Wait up to eight seconds after the write for a complete status frame from `FFE1`. Decode the first frame that passes the framing checks, then disconnect. See [firmware architecture](ARCHITECTURE.md) for worker ownership and cleanup after errors.

**Keep incoming ATT MTU exchange enabled.** The tested batteries initiated negotiation. The [pinned SDK configuration](../sdkconfig.defaults) enables the peripheral role and GATT server so NimBLE can answer, even though Batdog only initiates connections. The decoder accepts both a single notification and fragmented frames. See the [measured exchange](VERIFICATION.md#battery-protocol).

## Response framing

The response starts with `00 00 LL 01 93 55 AA`. Byte 2 (`LL`) counts the bytes after the length byte and before the checksum. Total size is `LL + 4`, including the final checksum byte. The checksum is the low eight bits of the sum of all preceding bytes. Batdog accepts status frames from 101 to 259 bytes.

The [assembler](../main/redodo_protocol.cpp) searches a bounded 259-byte buffer for complete frames. A corrupt checksum or a misleading length in an earlier prefix cannot hide a later valid frame. If no complete frame arrives before timeout or disconnect, the worker returns `response_timeout_or_disconnect`.

## Decoded fields

Offsets are decimal, starting at the first byte of the frame as byte 0. Multi-byte values are little-endian. `u` means unsigned, `i` means signed two’s complement, and the number is the width in bits. Batdog ignores unlisted payload bytes.

| Bytes | Type | [Dashboard API](API.md) field and conversion |
| --- | --- | --- |
| 12–13 | u16 | `voltage_v` = raw mV ÷ 1,000 |
| 16–23 | 4 × u16 | `cells_v` = raw mV ÷ 1,000 per cell |
| 24–47 | 12 × u16 | Remaining cell slots must all be zero |
| 48–51 | i32 | `current_a` = raw mA ÷ 1,000 |
| 52–61 | 5 × i16 | `temperature_slots_raw_c`, unscaled |
| 62–63 | u16 | `remaining_ah` = raw value ÷ 100 |
| 64–67 | u32 | `reported_capacity_ah` = raw value ÷ 100 |
| 68–71 | u32 | `heater_raw` |
| 76–83 | u64 | `protection_raw`, exposed as a hexadecimal string |
| 84–87 | u32 | `balancing_raw` |
| 90–91 | u16 | `soc_pct`, whole percent |
| 92–95 | u32 | `soh_raw` |
| 96–99 | u32 | `cycles` |

The decoder accepts 8–16.8 V, −1,000 to +1,000 A and 0–100% SOC. Each of the first four cells must report 1,500–4,500 mV. Their sum must agree with pack voltage within 1 V. These are firmware plausibility checks. A failed decode leaves the previous sample intact.

## Measurement confidence

- **Compared with the Redodo app.** SOC matched for three packs. Pack voltage matched at the app’s one-decimal precision.
- **Current direction.** The [known-discharge test](VERIFICATION.md#battery-protocol) confirmed negative current under load on one pack. Positive charging and current magnitude still need comparison. HTTP details reflect this distinction in `current_sign_verification`. USB `battery_sample` still reports `current_sign` as `unverified`.
- **Provisional.** Reported capacity has exceeded nominal capacity and raw health has exceeded 100. Temperature slot assignments, cycle count and flag meanings lack independent verification. Zero slots alone cannot identify how many sensors are present. See [capacity and measurement limits](ANALYTICS.md#capacity-and-measurement-limits) for how Batdog uses these readings.
- **Synthetic tests.** The [decoder fixture](../tests/redodo_protocol_test.cpp) exercises signed values, every split of a 104-byte frame, corruption, resynchronization and profile rejection. The [discovery cases](../tests/battery_discovery_cases.hpp) inject parsed advertising fields. The [BLE fixture](../tests/battery_ble_test.cpp) simulates incomplete GATT profiles, both write modes, fragmented notifications, late callbacks and cleanup failures. It drives callbacks synchronously, so actual radio behavior and task timing still require [hardware checks](DEVELOPMENT.md#ble-diagnostics-on-hardware). Keep identities and raw captures out of Git.
