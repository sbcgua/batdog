# On-device analytics and local naming

Firmware 0.6.0 adds RAM-only battery analytics, optional network time, and mDNS. It is built and deployed on the T8; user UI review is next. Eight native suites, 65 Python tests, eight simulator groups and Edge fixtures pass. Real device checks cover settings persistence, four battery refreshes, relative-to-calendar minimum timestamps, actual UI rendering and TLS/BLE/HTTP memory coexistence. Same-LAN `batdog.local` resolution remains a user check because the validation runner reaches the device through a routed subnet boundary.

## Battery details

Prepared 0.6.2 also displays signed power beside the current row: pack voltage × signed current from the same reading, rounded to one decimal watt. Positive means charging, negative means discharging; missing input gives Unknown. This is browser-side arithmetic with no added device storage or history. Current text is green for fresh Charging, red for fresh Discharging, and neutral for Idle, stale, unavailable or offline readings. The existing activity deadband applies; card colors and the estimate averaging policy are unaffected.

The cards stay compact. Open a battery to see the following near the top of its detail view:

- SOC chart: rolling 24 hours, ten-minute buckets, latest successful reading per bucket. A missing bucket breaks the line; cached readings are never copied into empty buckets. Polling can be faster or slower than chart resolution. The chart does not initiate BLE reads.
- Lowest SOC: all successful observations since restart/registration, independent of the chart window. Equal minima retain the first occurrence. Show a calendar date in the browser's timezone after NTP synchronization; otherwise show elapsed days/hours/minutes. Earlier observations can be dated approximately after the first synchronization using their monotonic age.
- Discharge session: starts with observed discharge, includes subsequent idle, resets on observed charging. Durations display hours with one decimal. This observes sampled states; it cannot detect a complete charge event between polls.
- Time to empty/full: latest BMS remaining Ah divided by average discharge-current magnitude, or nominal full Ah minus remaining Ah divided by average charging current. Start with one observation, average two when available, then use the latest three successful readings in that direction. Idle, a direction change, or a prolonged interruption clears the average. Idle/stale/error readings have no estimate. Targets are reported 0% and 100% SOC, respectively. Charging can taper, so the estimate is explicitly at the recent rate.

Activity uses the existing +/-0.05 A deadband. Three consecutive failed *completed checks* pause the discharge session at its last successful reading and clear the estimate window; the worker's internal connection retry is not a separate missed check. Also pause after a gap longer than three configured intervals plus one minute, even if no checks occur (for example Off/OTA). With checks Off, use three 60-second periods plus one minute. Recovery excludes the unobserved gap and marks the session as interrupted. Before an interruption is established, the displayed session duration advances; identifying an interruption may reduce that provisional duration back to the last successful reading. A later observed charge resets the session and interruption marker.

All history, minima, duration and averaging state reset on software restart, firmware update, power loss, or battery removal. Rename does not reset them. No analytics samples or counters are written to flash. A first discharge observation after restart starts a new observed session; its real-world start might be earlier.

## Capacity and measurement limits

Current magnitude, positive charging, remaining Ah and the BMS full-capacity field still lack complete hardware/app comparison. Earlier captures include capacity values above nominal. Do not automatically trust a plausible-looking reported capacity as verified. The implementation therefore uses a saved nominal capacity, default 100 Ah, until BMS full-capacity semantics can be confirmed. A 50 Ah battery needs its own override. This setting affects charge estimates, not battery/BMS settings or the decoder.

An inconsistent remaining capacity above nominal gives no charging estimate (rather than a false zero); reported 100% is the full endpoint. Reported 0% is the empty endpoint. No extrapolation from voltage is used. Estimates are approximate, rounded only for display, and explicitly labeled with the nominal capacity and provisional measurement status.

## Local URL and network time

Default URL: `http://batdog.local/`. The IP address still works. mDNS operates on the local multicast network; isolation/VLAN/firewall/client resolver behavior can prevent discovery. `network status` reports both the configured hostname and the current mDNS responder name, which can differ after a name conflict.

NTP defaults to the current IPv4 gateway (`router`), without a public-server fallback. A router must actually offer NTP to synchronize. A hostname/IPv4 override can be saved through USB. Synchronization is asynchronous and does not gate BLE monitoring or local startup confirmation. A temporary NTP/network outage after successful synchronization does not discard time; the monotonic/epoch anchor continues this boot. Durations/history ordering always use monotonic time, so NTP corrections do not change them. No RTC module or persistent clock state is required.

The managed mDNS dependency is pinned to `espressif/mdns` 1.15.1, with its registry checksum in `dependencies.lock`. Only the station HTTP service is advertised; browse/console/other interface features are disabled. Its internal interface capacity is two because the component's duplicate-interface check initializes two entries even with only STA enabled; a one-entry configuration produces a compiler warning. The component's default 4096-byte task stack is retained. References: [mDNS component](https://components.espressif.com/components/espressif/mdns/versions/1.15.1), [ESP-IDF SNTP service](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32/api-reference/network/esp_netif_programming.html#sntp-service).

During hardware validation, the router did not synchronize time within the bounded observation. A temporary `pool.ntp.org` override did, and existing minimum-SOC records acquired calendar timestamps without another battery read. The router default was restored. The synchronized anchor remains usable this boot; after restart, dates require another synchronization. Configure an available server if the router does not provide NTP.

## USB settings

Use the existing host environment. Close serial monitors before opening another COM helper. Enumerate the port if it changed:

```powershell
./.tools/venv/Scripts/python.exe tools/device.py ports
./.tools/venv/Scripts/python.exe tools/settings.py --port COM4 status
./.tools/venv/Scripts/python.exe tools/settings.py --port COM4 hostname batdog
./.tools/venv/Scripts/python.exe tools/settings.py --port COM4 ntp router
./.tools/venv/Scripts/python.exe tools/settings.py --port COM4 ntp pool.ntp.org
```

`status` prints the stable battery IDs and their current nominal capacities. Substitute the actual ID for this synthetic example:

```powershell
./.tools/venv/Scripts/python.exe tools/settings.py --port COM4 capacity --battery 020000000001-0 --ah 50
```

Names use a single lowercase DNS label, without `.local`; NTP hostnames/IPv4 addresses are limited to 63 characters. Nominal capacities accept 1-1000 Ah, saved to 0.001 Ah resolution. Changes apply without reboot and survive updates/restarts. Unchanged settings do not rewrite NVS. Device hostname/NTP settings use `batdog_network/settings`; capacity overrides use stable address/type keys in `batdog_capacity`. The registry v1 blob, monitoring interval, Wi-Fi credentials and OTA identity remain compatible. Saved capacity overrides remain associated with an identity if it is removed/re-added; analytics start empty.

Equivalent firmware console commands: `network status`, `network hostname <name>`, `network ntp <router|server>`, `monitor capacities`, `monitor capacity <stable-id> <Ah>`.

## RAM and API budget

The raw chart is 144 bytes per battery (1440 bytes for ten). The native build measures 232 bytes per analytics object (compile-time limit 240), including minimum/session/current-average metadata, plus ten nominal-capacity doubles: 2400 bytes total for the ten-pack analytics/capacity state. No PSRAM or flash-history partition is needed. During a bounded real test with four BLE refreshes, HTTP details and three pinned TLS handshakes/authentication rejections, the minimum recorded free heap was 20540 bytes. End-of-test free heap was 66172 bytes with a 55296-byte largest free block. This is coexistence evidence, not a long-term heap trend or authenticated-upload test.

`GET /api/batteries/<id>` adds `analytics`; `/api/state` does not carry history. History is 288 hex characters, two per oldest-to-newest slot, `ff` for missing. `slot_ms` is 600000; `end_age_ms` is the age of the newest bucket's start. This avoids allocating 144 JSON nodes per request. The browser draws the chart with Canvas and fetches details only while a battery is open. No library/CDN/frontend build is introduced.

Prepared 0.6.1 UI revision: `/api/state` adds only `estimate_target` and `estimate_hours` to each battery summary, using the same estimate policy as details. Cards show signed current first, then hours to full/empty when available. Idle, stale/error and offline states omit the estimate; the browser also removes it when the cached sample ages past its limit. Cards do not fetch per-battery details/history. Voltage remains available in details/API. The visible label is now `Discharge session` with a small question-mark tooltip explaining idle time, reset and excluded gaps; it works on hover, keyboard focus and tap. B1 is selected and embedded as the favicon; A2 remains as a design alternative. This revision is built/tested and the user reports the OTA update works; the device is no longer on COM. The user also reports router NTP and mDNS now work after router configuration changes. Calendar formatting follows the browser default locale/timezone through bare toLocaleString(); no explicit regional format is forced.

Validation includes pure native analytics policy, actual monitor adapter and network-service sources against host SDK seams, simulator API checks, Python settings validation, and Edge fixtures with phone/desktop detail screenshots. The real image is 1297792 bytes with 34% free in either OTA slot. USB flash hashes, startup confirmation, 20 serial pings/parser recovery/reboot/reopen, retained four-entry registry/names/suffixes/Wi-Fi/OTA certificate and ten-minute interval passed. The 50 Ah nominal override and temporary hostname/NTP override survived reboot; defaults were restored and survived the subsequent smoke-test reboot. Four real refreshes succeeded. The actual page/detail/chart also rendered in Edge at 390px without overflow or runtime errors. The existing real HTTP suite passed with a 780.99ms maximum sampled GET during a scan.

Ignored evidence is under `build/ttgo-t8/analytics-*.json`, the dated build/HTTP logs, `serial-analytics-smoke.log`, and `build/web-tests/analytics-live-*`. User review, same-LAN mDNS resolution, longer analytics stability, real current/capacity app comparison and the broader authenticated OTA interruption/rollback checks remain separate validation items. The new firmware has not undergone a 24-hour analytics run; the earlier 24-hour report applies to 0.5.0.
