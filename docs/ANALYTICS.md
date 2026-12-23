# Read the battery details

Tap a battery card to see its state of charge (SOC), recent history, discharge session and electrical readings. **History lives in RAM.** Restarting, updating firmware or losing power clears it for every battery. Removing a battery clears its history. Renaming it preserves its history.

## Battery details

| Reading | How to interpret it |
| --- | --- |
| SOC over the last 24 hours | Each ten-minute slot shows its latest successful reading. A gap means no sample was recorded in that slot. Opening the chart uses cached data. |
| Lowest SOC since restart | The lowest reading since startup or registration, even if it falls outside the chart. Ties keep the first occurrence. |
| Discharge session | Elapsed time from the first observed discharge, including idle periods. Observed charging resets it. Tap the question mark for a reminder. |
| Time to empty or full | Estimated hours to 0% or 100% at the recent current. The estimate disappears for idle, stale, failed or offline readings. |
| Signed current | The interface treats values above +0.05 A as charging and below −0.05 A as discharging. Values in between are idle. |
| Power | Just below the chart, the browser shows pack voltage multiplied by signed current from the same sample, rounded to one decimal watt. Fresh positive readings appear green and negative readings red. Zero and stale values stay neutral. Missing inputs give **Unknown**. |

Dates use the browser's language and time zone. Until the monitor synchronizes its clock, the minimum shows a relative age. Earlier observations can acquire approximate dates after synchronization without another battery read.

The card and the details panel can receive readings at different times. Each tracks the age of its own reading. A pending check keeps the previous estimate visible while that reading is fresh. If details fail to load, the panel keeps the last readings with neutral colors and hides the estimate until it receives fresh data.

### Why a discharge session can get shorter

After three consecutive failed checks, the monitor pauses the session at the last successful reading. An internal connection retry belongs to the same check. A gap longer than three configured intervals plus one minute also pauses the session. With automatic checks off, that limit is four minutes.

Before a pause is established, the displayed time continues to advance. When a pause is detected, the unobserved time is removed. On recovery the display marks the gap as excluded. A complete charge or discharge between samples can go undetected.

## Capacity and measurement limits

Batdog starts with the latest current reading, then averages up to three successful observations in the same direction. Idle, a direction change or a prolonged interruption clears the average.

- **Time to empty** divides the latest remaining amp-hours (Ah) by average discharge current magnitude.
- **Time to full** divides nominal capacity minus remaining Ah by average charging current. Charging can slow near full. If remaining Ah exceeds nominal capacity, the estimate is unavailable unless the pack already reports 100%.

**The default nominal capacity is 100 Ah.** For a 50 Ah pack, [set its capacity](#usb-settings) to 50 Ah. This changes the charge estimate only. The setting stays associated with the Bluetooth identity even after removal and re-registration.

If **Saved capacity unavailable** appears, Batdog keeps reading the pack and can still estimate time to empty. It hides time to full until you [save a valid capacity over USB](#usb-settings), even if the correct value is 100 Ah. Removing and re-adding the battery leaves the saved setting intact.

Negative current was confirmed under load. Positive charging, current magnitude, capacity fields and temperature-slot meanings still need hardware comparisons. Some reported capacities have exceeded nominal values. Treat the estimates, raw health and status fields as provisional. Zero temperature slots may be unused. See [measurement confidence](PROTOCOL.md#measurement-confidence) for the evidence.

## Local URL and network time

Open [batdog.local](http://batdog.local/) on the same network. If the name fails, try the device IP address. Local name discovery (mDNS) depends on multicast reaching your client. The configured name and responder name can differ after a name conflict. The status command below reports both.

The default time server is the router's IPv4 gateway. If the router has no NTP service, set a server explicitly. Batdog does not automatically contact a public server. Time synchronization runs in the background. Once synchronized, the monitor keeps its time reference through temporary network outages until restart. Scheduling, durations and chart order use uptime.

## USB settings

Set up the [Windows tools](SETUP.md), close any serial monitor, and run these commands from the repository root. Substitute your port for `COM4`.

```powershell
./.tools/venv/Scripts/python.exe tools/device.py ports
./.tools/venv/Scripts/python.exe tools/settings.py --port COM4 status
```

Use the stable ID printed by `status` in place of the synthetic battery ID below. Run only the command for the setting you want to change.

| Goal | Example |
| --- | --- |
| Set a 50 Ah capacity | `./.tools/venv/Scripts/python.exe tools/settings.py --port COM4 capacity --battery 020000000001-0 --ah 50` |
| Restore the default hostname | `./.tools/venv/Scripts/python.exe tools/settings.py --port COM4 hostname batdog` |
| Choose a public NTP server | `./.tools/venv/Scripts/python.exe tools/settings.py --port COM4 ntp pool.ntp.org` |
| Use the router for NTP | `./.tools/venv/Scripts/python.exe tools/settings.py --port COM4 ntp router` |

Use a single lowercase DNS label without `.local` for the hostname. Both hostname and NTP server accept up to 63 characters. Capacity accepts 1–1000 Ah at 0.001 Ah resolution. Changes apply immediately and survive restart. Unchanged settings skip the flash write.

For a serial terminal, use `network status`, `network hostname <name>`, `network ntp <router|server>`, `monitor capacities` or `monitor capacity <stable-id> <Ah>`.

## RAM and API budget

- [Analytics storage](../main/battery_analytics.hpp) uses 144 bytes of chart data per battery. The native build measured 232 bytes per analytics object including the chart, with a compile-time limit of 240. Including nominal capacity doubles, the measured total for ten batteries is 2,400 bytes.
- `GET /api/state` includes `estimate_target` and `estimate_hours`. Only the [battery details endpoint](API.md#battery-details) returns the full `analytics` object, including the 288-character encoded history.
- From 0.6.3, an unreadable saved capacity adds `capacity_error` to the affected battery. Its `analytics.nominal_capacity_ah` is `null` and `capacity_source` is `unavailable`. An unreadable interval adds `monitoring.interval_error` to the overview. These warnings clear after a successful save.
- [Network settings](../main/network_services.cpp) use `batdog_network/settings`. [Capacity overrides](../main/monitor_service.cpp) use stable address/type keys in `batdog_capacity`. The registry stays at version 1.
- The [mDNS component](https://components.espressif.com/components/espressif/mdns/versions/1.15.1) is pinned in [dependencies.lock](../dependencies.lock). Only the station HTTP service is advertised. The two-entry interface setting accommodates the component's duplicate-interface check. See [SDK defaults](../sdkconfig.defaults) and the [ESP-IDF SNTP service](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32/api-reference/network/esp_netif_programming.html#sntp-service).
