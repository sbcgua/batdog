"""Run inside the pinned ESP-IDF image; no host SDK is needed."""
import json
import os
from pathlib import Path
import subprocess
import sys
import shutil


def main():
    root = Path(__file__).resolve().parent.parent
    settings = json.loads((root / "tools/toolchain.json").read_text())
    sdk = Path(os.environ["IDF_PATH"])
    idf = [sys.executable, str(sdk / "tools/idf.py")]
    version = subprocess.check_output(idf + ["--version"], text=True).strip()
    if version != f"ESP-IDF {settings['idf_version']}":
        raise RuntimeError(f"Unexpected SDK: {version!r}; expected {settings['idf_version']}")
    build = root / "build" / settings["board"]
    build.mkdir(parents=True, exist_ok=True)
    # Retain exact pinned SDK references for debugging from Windows, where the
    # agent can read build output but cannot currently enter the WSL container.
    reference = build / "sdk-reference"
    for relative in (
        "components/esp_rom/include/esp_rom_uart.h",
        "components/bt/host/nimble/nimble/nimble/host/include/host/ble_gap.h",
        "components/bt/host/nimble/nimble/nimble/host/include/host/ble_att.h",
        "components/bt/host/nimble/nimble/nimble/host/src/ble_att.c",
        "components/bt/host/nimble/nimble/nimble/host/src/ble_att_svr.c",
        "components/bt/host/nimble/nimble/porting/nimble/include/os/os_mbuf.h",
    ):
        source = sdk / relative
        if source.is_file():
            destination = reference / relative
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, destination)
    compiler = shutil.which("c++")
    if not compiler:
        raise RuntimeError("The pinned container must provide a host C++ compiler for protocol tests")
    test_binary = build / "redodo_protocol_test"
    subprocess.run([compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(root / "main"),
                    str(root / "main/redodo_protocol.cpp"), str(root / "tests/redodo_protocol_test.cpp"),
                    "-o", str(test_binary)], check=True)
    subprocess.run([str(test_binary)], check=True)
    # sdkconfig is generated, never hand-maintained. Otherwise its previous
    # CONFIG_BT_ENABLED=n would override the checked-in phase-2 defaults.
    (build / "sdkconfig").unlink(missing_ok=True)
    # Keep target-specific generated configuration out of the source root.
    subprocess.run(idf + ["-B", str(build), "-D", f"SDKCONFIG={build / 'sdkconfig'}",
                         "-D", f"SDKCONFIG_DEFAULTS={root / 'sdkconfig.defaults'}", "build"],
                   cwd=root, check=True)
    (build / "build-environment.json").write_text(json.dumps({
        "idf_version": version,
        "target": settings["target"],
        "board": settings["board"],
        "image_lock": json.loads((root / "tools/idf-image.lock.json").read_text()),
    }, indent=2) + "\n")
    print(f"Artifacts ready: {build}", flush=True)


if __name__ == "__main__":
    main()
