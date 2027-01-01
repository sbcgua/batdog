# Verification record

Use these results to compare a new build or board with a known deployment. See [development and diagnostics](DEVELOPMENT.md) for repeatable checks and the [roadmap](../ROADMAP.md) for unverified cases. The [2026 development log](archive/DEVELOPMENT-LOG-2026.md) preserves the original investigations. For design history, see the [initial plan](archive/INITIAL-PLAN.md), [original audit](archive/AUDIT.md) and [maintainability plan](archive/AUDIT-v2.md).

## TTGO T8 hardware

The [USB probe](archive/DEVELOPMENT-LOG-2026.md#phase-1-verified-and-complete-2026-10-17) found an ESP32-D0WD revision 1.0, 4 MiB flash and a CP210x USB bridge on the tested T8 v1.8. PSRAM capacity was never measured. [Power-loss testing](archive/DEVELOPMENT-LOG-2026.md#physical-power-loss-persistence-and-blewi-fi-coexistence-2026-11-14) and [standalone Safari use](archive/DEVELOPMENT-LOG-2026.md#management-ui-and-standalone-safari-acceptance-passed-2026-11-14) covered operation without a connected development computer.

### Battery protocol

- [Four RG24 packs](archive/DEVELOPMENT-LOG-2026.md#session-resumed-room-change-and-fourth-battery-tested-2026-10-20) responded without pairing or a PIN, including 50 Ah and 100 Ah models. The [first successful reads](archive/DEVELOPMENT-LOG-2026.md#firmware-021-mtu-exchange-and-real-telemetry-verified-2026-10-18) followed a fix for battery-initiated MTU exchange. The observed ATT MTU was 131 with one 105-byte notification per successful read.
- [Redodo app comparisons](archive/DEVELOPMENT-LOG-2026.md#user-app-comparison-aliases-and-current-direction-test-2026-10-18) agreed on charge percentage and voltage at display precision for three packs. A known load confirmed negative discharge current on one pack. See [measurement confidence](PROTOCOL.md#measurement-confidence) for the remaining uncertainties.

### Installation and updates

The user supplied a [successful HTTPS update result](archive/DEVELOPMENT-LOG-2026.md#2026-12-10---first-real-https-upload-passed-host-upload-progress) for 0.4.0. The [0.6.0 USB deployment](archive/DEVELOPMENT-LOG-2026.md#2026-12-10---analyticsntpmdns-implemented-and-deployed-as-060) covered four real refreshes, saved settings and time synchronization with a temporary NTP override.

For 0.6.3 the user reported a successful OTA update and roughly a day of stable use. Supplied status confirmed the expected image in `ota_1` with HTTPS ready. At 155 seconds and 16 h 27 min of uptime, free heap was 39,848 and 39,168 bytes respectively. The minimum stayed at 22,840 bytes and the largest block grew from 29,696 to 32,768 bytes. Local checks passed with 66 Python tests, nine native suites, Node, Edge and the T8 build. Failure and rollback tests used simulated SDK calls.

## Four-pack monitoring

These user-supplied T8 recordings paired HTTP state and authenticated HTTPS status every 30 seconds. A transport failure means at least one request in a pair failed. None of the runs showed an uptime decrease or a failed state build.

| Firmware and recording (2026) | Duration | Poll pairs | Transport failures | Minimum heap since boot | BLE outcome |
| --- | ---: | ---: | ---: | ---: | --- |
| [0.6.4, Dec 16–18](archive/DEVELOPMENT-LOG-2026.md#2026-12-18---automatic-monitoring-on-064) | 46 h 19 min | 5,556 | 36 | 2,136 B | Cleanup fault blocked all reads |
| [0.6.5, Dec 18–21](archive/DEVELOPMENT-LOG-2026.md#2026-12-21---four-pack-monitoring-on-065) | 72 h | 8,633 | 4 | 8,956 B | All 72 periods of failed readings recovered |
| [0.6.6, Dec 23–26](archive/DEVELOPMENT-LOG-2026.md#2026-12-27---four-pack-monitoring-on-066) | 72 h | 8,633 | 18 | 2,004 B | All 35 periods of failed readings recovered |

### BLE cleanup and retries

The 0.6.4 fault first appeared at **69 h 11 min of device uptime** during automatic checks. The recorder lacked the cleanup stage. A [simulation](archive/DEVELOPMENT-LOG-2026.md#2026-12-18---ble-recovery-tests-on-065) reproduced a persistent fault when the host removed a link before the disconnect callback. The exact hardware trigger remains unknown.

Neither later run observed a cleanup fault. **Recovery from a cleanup fault has only been verified in simulation.** Ordinary connection failures did occur. On 0.6.6, 203 of 238 newly observed retries succeeded. The other 35 operations failed twice. In each case a later check recovered. All 351 observations of failed checks retained the previous sample time and values.

### Heap and stack headroom

In a [USB comparison on 0.6.4](archive/DEVELOPMENT-LOG-2026.md#2026-12-15---usb-heap-comparison-on-064), the minimum stayed at 39,512 bytes through dashboard and BLE activity. It fell to 32,908 during TLS handshakes and 17,552 when paired with HTTP. These controls sent no authenticated request.

On 0.6.6, [all three new lows](archive/DEVELOPMENT-LOG-2026.md#heap-pressure-during-paired-polling) appeared in successful pairs with BLE busy. Daily median heap and largest block under comparable load showed no sustained decline. The reported minimum combines regional low points that can occur at different times. It cannot establish an instantaneous low, a failed allocation or a cause. Workloads differed between runs.

| Minimum observed in bytes | 0.6.5 | 0.6.6 |
| --- | ---: | ---: |
| Free heap with state response buffered | 22,952 | 13,556 |
| Largest block with state response buffered | 12,288 | 11,264 |
| Unused main stack | 2,040 | 2,008 |
| Unused BLE worker stack | 5,104 | 5,200 |
| Unused HTTP stack | 4,656 | 4,620 |
| Unused HTTPS stack | 4,876 | 4,868 |

## Integration baseline

**Firmware 0.6.6 on the T8.** The [five-minute T8 recording](archive/DEVELOPMENT-LOG-2026.md#2026-12-23---short-t8-run-on-066) passed all 150 pairs. It and all 8,616 successful HTTPS replies in the extended run confirmed the local application digest `5f0a9f0084a7795f65adddf8591fd14ad2dfe3e2f2ff64269d115a04ee0b1cf1`. The recorder cannot establish the update method, a slot change or manual UI and USB acceptance.

**Local build and tests.** [December 23 integration](archive/DEVELOPMENT-LOG-2026.md#2026-12-23---phase-37-integration-on-066) passed formatting, lint, 99 Python tests, ten native suites, Node, Edge and the ESP-IDF 5.5.6 T8 build. Targeted clang-tidy, AddressSanitizer and UndefinedBehaviorSanitizer checks passed.

| Local measurement | Result |
| --- | --- |
| Application image | 1,319,952 bytes, 33% of the slot free |
| Static DRAM | 38,500 bytes data and 33,912 bytes BSS, including the 14,120-byte store and 7,176-byte discovery table |
| [Per-battery runtime layout](archive/DEVELOPMENT-LOG-2026.md#2026-12-22---phase-344-per-battery-runtime-state) | 440 bytes on ESP32, comprising 200 bytes of cache, 232 of analytics and 8 of nominal capacity |
| Compiler frame estimates | BLE worker 2,144 bytes, query 704 bytes per function. Device stack headroom is measured separately above. |
| Full HTTP fixture | 19,934 JSON bytes, 21,504 peak tracked bytes, 1,024-byte largest allocation |

The [host fixture](archive/DEVELOPMENT-LOG-2026.md#2026-12-15---http-resource-validation) fills ten batteries, 24 operations and 32 candidates. Peak tracked allocations fell from 116,364 bytes to 21,504 with the response rewrite. This excludes allocator overhead, transport, TLS, BLE and stacks. The virtual 72-hour exercise used simulated time and completed 4,320 polls, 11,170 attempts and 2,550 terminal failures.

**Hosted CI.** [GitHub Actions run 51108704926](archive/DEVELOPMENT-LOG-2026.md#hosted-windows-path-failure-and-ci-split) passed all three jobs on `4486169`. That result applies to the earlier automation baseline. Hosted verification of the integrated revision remains open.

## Dashboard diagnostics on 0.6.7

**Local T8 build, January 1, 2027.** The application grew by 3,120 bytes from the [integration baseline](#integration-baseline) to 1,323,072 bytes, with 33% of the slot free. Static DRAM stayed at 72,412 bytes. Offline image validation returned digest `43dd9bd8b35148cdb448b6076afbfaa5a024a9ed32ddf224dad9a4f8bc819cc1`. All four embedded assets matched the checkout.

The [HTTP fixture](../tests/http_resources_test.cpp) measured a 243-byte diagnostics reply including a retained cleanup error. It used one 1,024-byte block. Failing that allocation returned HTTP 503 without incrementing the state failure counter. The full state fixture remained at 19,934 JSON bytes and 21,504 peak tracked bytes. The simulated 72-hour counts matched the baseline. The HTTP suite passed AddressSanitizer and UndefinedBehaviorSanitizer.

Formatting, lint, 99 Python tests, the simulator, ten native suites and the SSH build passed. Edge timed out at startup on the first run. The separate rerun passed with the native readings replay and a 320-pixel diagnostics layout. Hosted CI for this build remains unverified.

**User-reported deployment.** The user flashed 0.6.7 on the T8 and reported that the dashboard diagnostics looked good and worked in initial use. No status capture or extended recording accompanied this report. The running image digest and longer-term measurements remain unverified.
