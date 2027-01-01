# Windows builder investigation

Historical findings from October–December 2026. For current commands, see the [builder guide](../WSLC.md). The original investigation is preserved in Git history for `docs/WSLC.md` before the documentation cleanup.

## Why the project uses SSH

On 2026-10-20, ordinary Windows builds worked, but the restricted account could run `wslc version` without being able to list images. The tested versions were wslc 3.0.3.0 and Codex CLI 0.163.0. The legacy environment returned `ERROR_FILE_NOT_FOUND` for the image list and `E_ACCESSDENIED` for WSL distribution enumeration.

A separate MXC startup probe printed `MXC_OK` and exited successfully. The image-list probe still returned `E_ACCESSDENIED`, and a later MXC SSH probe failed before authentication. These observations did not identify the underlying denied operation. Changing sandbox selection alone did not restore the tested workflow.

The project kept Windows as the USB host and selected a persistent SDK container with a loopback-only SSH endpoint. The alternative approaches considered included installing a second native SDK, working inside WSL2, and forwarding USB to a development container. The chosen setup needed no USB forwarding, host service changes or broadening of Windows key permissions.

## What was verified

| Date | Observation |
| --- | --- |
| 2026-10-22 | The launcher initially rejected a valid publication because wslc exposed top-level `Ports`. The checker was updated to verify that mapping as well as nested representations and to reject conflicting bindings. |
| 2026-10-22 | SSH from the restricted account reached authentication but could not open the original account's private key. A separate account-owned project key and explicit public-key authorization resolved this. The probe returned `BATDOG_BUILDER_OK`, `builder` and `ESP-IDF v5.5.6`. |
| 2026-10-22 | A writable SDK bookkeeping directory, process-local trust for the two SDK repositories and a fresh output directory addressed root-owned files. The first successful SSH build produced the 1,048,784-byte 0.3.0 image. Native protocol and 44 host tests passed. |
| 2026-11-14 | Reauthorizing the existing public key restored access after a public-key rejection. The original host pin and container were retained. |
| 2026-12-10 | Starting the stopped container restored the saved agent authorization. Probe and firmware build passed. Direct HTTP, TLS and browser checks used a separate network path. A routed-subnet test could not establish same-LAN mDNS behavior. |

The first successful build log was `build/ttgo-t8/build-ssh-20261022T200907230788Z.log` with matching metadata, image information and hash records. Earlier root-owned output was retained under `build/history/legacy-root-20261022T200400322Z`. These local files are ignored by Git. See the [development log](DEVELOPMENT-LOG-2026.md) and [builder regression tests](../../tests/test_ssh_builder.py).
