# Preview and test the web interface

The [simulator](../tools/dev_server.mjs) serves the same [HTML, CSS, JavaScript and icon](../main/web/) that ship in firmware. It runs on Node.js 24 or newer using only built-in modules. You can try the interface without an ESP32, real batteries or credentials.

## Run the demo

From the repository root, run

```powershell
node tools/dev_server.mjs
```

1. Open [the local preview](http://127.0.0.1:8080/). The saved list starts empty.
2. Choose **+ Add** to scan, then **Add** beside a battery. Choose a name and save. The card appears after a simulated read.
3. Open a card to check power and other details, refresh, rename or remove it. Under **Settings**, change the five-minute interval or turn automatic checks off.
4. Edit files in `main/web/` and reload the browser to see changes. All tabs share one simulated device.
5. Try **Settings → Restart device**. Confirming clears readings, history, jobs and scan results while keeping registrations and settings. Stopping Node with **Ctrl+C** clears everything.

| Battery | Charge | Current | Activity |
| --- | ---: | ---: | --- |
| Demo Full | 100% | 0 A | Idle |
| Demo Half | 50% | 0 A | Idle |
| Demo Load | 80% | −4 A | Discharging |
| Demo Charge | 30% | +5 A | Charging |

The readings stay constant so you can compare layouts. A successful refresh renews the timestamp. These values are synthetic. See [measurement limits](ANALYTICS.md#capacity-and-measurement-limits) for what has been verified on real packs.

## Try other scenarios

| Goal | Command |
| --- | --- |
| Use another port | `node tools/dev_server.mjs --port 8081` |
| Preview on a phone | `node tools/dev_server.mjs --host 0.0.0.0` |
| See a failed refresh | `node tools/dev_server.mjs --fail-refresh` |
| List options | `node tools/dev_server.mjs --help` |

For a phone preview, use a trusted network and open `http://<computer-LAN-IP>:8080/` on the phone. The host option makes the shared demo available on all interfaces. Check the computer's firewall if the page does not load.

With `--fail-refresh`, add **Demo Load** and refresh it. Registration succeeds, then subsequent checks report `response_timeout_or_disconnect`. The previous reading and its age should remain visible, with an error and no time estimate.

## What the simulator models

The server runs one job at a time, shares duplicate requests, and retains up to 24 jobs. A scan takes about 500 ms and a read about 700 ms. Periodic reads continue with the page closed. [The analytics model](../tools/analytics.mjs) simulates history, estimates and discharge sessions. Radio retries, flash persistence and real heap use need separate hardware checks.

| Route | Behavior |
| --- | --- |
| `GET /api/state` | Return cached cards, monitoring settings, operations and discoveries |
| `GET /api/batteries/<id>` | Return cached details including analytics |
| `POST /api/scan` | Queue discovery and update the scan generation on completion |
| `POST /api/register` | Check identity, scan generation and labels, then queue a verification read |
| `POST /api/refresh` | Refresh the fleet, honoring `only_stale` and sharing pending work |
| `POST /api/batteries/<id>/refresh` | Queue or share an individual read |
| `POST /api/batteries/<id>/rename` | Update the name and optional suffix |
| `POST /api/batteries/<id>/remove` | Remove a battery if it has no pending job |
| `POST /api/settings` | Set `interval_minutes` to 1–60, or 0 for Off |
| `POST /api/restart` | Send `{"confirm":true}` to simulate a restart. An active read or scan returns HTTP 409. |

POST requests use `Content-Type: application/json` and `X-Batdog-Request: 1` with a maximum body of 512 bytes. Keep the simulator aligned with the [HTTP handlers](../main/web_server.cpp), [monitor service](../main/monitor_service.cpp) and [scheduling policy](../main/monitor_core.cpp). Treat battery names as text and preserve the distinction between zero and missing readings.

## Check a change

```powershell
node tests/dev_server_test.mjs
node tests/web_smoke.mjs
```

- The [server tests](../tests/dev_server_test.mjs) exercise the simulator, API, CLI, scheduling and failure handling. Results go to `build/dev-server/result.json`.
- The [browser tests](../tests/web_smoke.mjs) use a separate fixture server and headless Microsoft Edge on Windows. Set `BATDOG_EDGE_PATH` if Edge is installed elsewhere. Screenshots and results go to `build/web-tests/`.

Check the narrow and desktop layouts, light and dark themes, touch controls, keyboard focus, stale readings and offline behavior. For favicon changes, see the [retained designs and packaging steps](design/favicon-options/README.md). To ship a change, [build the firmware](DEVELOPMENT.md) and follow the [update guide](OTA.md).
