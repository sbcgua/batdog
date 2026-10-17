"""Run inside the pinned ESP-IDF image; no host SDK is needed."""
import json
import os
from pathlib import Path
import subprocess
import sys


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
