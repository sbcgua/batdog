"""Run inside the pinned ESP-IDF image; no host SDK is needed."""
import json
import os
from pathlib import Path
import subprocess
import sys
import shutil


def prepare_tools_cache():
    """Use writable SDK bookkeeping without changing the installed toolchain."""
    installed = Path(os.environ.get("IDF_TOOLS_PATH", str(Path.home() / ".espressif")))
    if os.access(installed, os.W_OK):
        return
    # The pinned image installs binaries under /opt/esp as root. Component
    # manager also places mutable locks below IDF_TOOLS_PATH. Give an ordinary
    # builder its own cache and retain read-only links to those exact binaries.
    cache = Path.home() / ".espressif-batdog"
    cache.mkdir(parents=True, exist_ok=True)
    sources = [installed / name for name in ("tools", "python_env", "idf-env.json")]
    sources.extend(installed.glob("espidf.constraints.*.txt"))
    for source in sources:
        destination = cache / source.name
        if source.exists() and not destination.exists():
            destination.symlink_to(source, target_is_directory=source.is_dir())
    os.environ["IDF_TOOLS_PATH"] = str(cache)
    print(f"SDK writable cache: {cache}; installed binaries remain under {installed}", flush=True)


def main():
    root = Path(__file__).resolve().parent.parent
    settings = json.loads((root / "tools/toolchain.json").read_text())
    sdk = Path(os.environ["IDF_PATH"])
    prepare_tools_cache()
    # The pinned SDK is root-owned in the image, but SSH builds use builder.
    # Scope trust to these exact SDK repositories for this process and children;
    # do not change global Git settings or trust arbitrary mounted repositories.
    count = int(os.environ.get("GIT_CONFIG_COUNT", "0"))
    for repository in (sdk, sdk / "components/openthread/openthread"):
        os.environ[f"GIT_CONFIG_KEY_{count}"] = "safe.directory"
        os.environ[f"GIT_CONFIG_VALUE_{count}"] = str(repository)
        count += 1
    os.environ["GIT_CONFIG_COUNT"] = str(count)
    idf = [sys.executable, str(sdk / "tools/idf.py")]
    version = subprocess.check_output(idf + ["--version"], text=True).strip()
    if version != f"ESP-IDF {settings['idf_version']}":
        raise RuntimeError(f"Unexpected SDK: {version!r}; expected {settings['idf_version']}")
    build = root / "build" / settings["board"]
    build.mkdir(parents=True, exist_ok=True)
    print(f"Build account: uid={os.geteuid()} gid={os.getegid()}", flush=True)
    for path in (root, build.parent, build,
                 build / "sdk-reference/components/esp_rom/include",
                 build / "sdk-reference/components/esp_rom/include/esp_rom_uart.h"):
        if path.exists():
            info = path.stat()
            print(f"Build path: {path} uid={info.st_uid} gid={info.st_gid} "
                  f"mode={info.st_mode & 0o777:o} writable={os.access(path, os.W_OK)}", flush=True)
    # Retain exact pinned SDK references for debugging from Windows without
    # requiring an interactive shell in the build container.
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
    monitor_test = build / "monitor_core_test"
    subprocess.run([compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(root / "main"),
                    str(root / "main/monitor_core.cpp"), str(root / "tests/monitor_core_test.cpp"),
                    "-o", str(monitor_test)], check=True)
    subprocess.run([str(monitor_test)], check=True)
    analytics_test = build / "battery_analytics_test"
    subprocess.run([compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(root / "main"),
                    str(root / "tests/battery_analytics_test.cpp"), "-o", str(analytics_test)], check=True)
    subprocess.run([str(analytics_test)], check=True)
    network_test = build / "network_services_test"
    subprocess.run([compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(root / "main"),
                    "-I", str(root / "tests"), str(root / "tests/network_services_test.cpp"),
                    "-o", str(network_test)], check=True)
    subprocess.run([str(network_test)], check=True)
    # Compile the actual HTTP handlers against host I/O seams and pinned cJSON.
    cjson = sdk / "components/json/cJSON"
    cjson_object = build / "http_test_cjson.o"
    subprocess.run(["cc", "-I", str(cjson), "-c", str(cjson / "cJSON.c"), "-o", str(cjson_object)], check=True)
    ble_test = build / "battery_ble_test"
    subprocess.run([compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(root / "main"),
                    "-I", str(root / "tests"), "-I", str(cjson), str(root / "main/redodo_protocol.cpp"),
                    str(root / "tests/battery_ble_test.cpp"), str(cjson_object), "-o", str(ble_test)], check=True)
    subprocess.run([str(ble_test)], check=True)
    http_test = build / "web_server_test"
    subprocess.run([compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror",
                    "-I", str(root / "tests/http_stubs"), "-I", str(cjson), "-I", str(root / "main"),
                    str(root / "main/web_server.cpp"), str(root / "tests/web_server_test.cpp"),
                    str(cjson_object), "-o", str(http_test)], check=True)
    subprocess.run([str(http_test)], check=True)
    monitor_service_test = build / "monitor_service_test"
    subprocess.run([compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(root / "main"),
                    "-I", str(root / "tests"), "-I", str(cjson), str(root / "main/monitor_core.cpp"),
                    str(root / "tests/monitor_service_test.cpp"), str(cjson_object),
                    "-o", str(monitor_service_test)], check=True)
    subprocess.run([str(monitor_service_test)], check=True)
    resources = build / "http_resources_test"
    subprocess.run([compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-O2",
                    "-I", str(root / "tests/http_stubs"), "-I", str(cjson), "-I", str(root / "main"),
                    "-I", str(root / "tests"), str(root / "main/monitor_core.cpp"),
                    str(root / "main/web_server.cpp"), str(root / "tests/http_resources_test.cpp"),
                    str(cjson_object), "-o", str(resources)], check=True)
    subprocess.run([str(resources)], check=True)
    ota_test = build / "ota_policy_test"
    subprocess.run([compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(root / "main"),
                    str(root / "tests/ota_policy_test.cpp"), "-o", str(ota_test)], check=True)
    subprocess.run([str(ota_test)], check=True)
    ota_service_test = build / "ota_service_test"
    subprocess.run([compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(root / "main"),
                    "-I", str(root / "tests"), str(root / "tests/ota_service_test.cpp"),
                    "-o", str(ota_service_test)], check=True)
    subprocess.run([str(ota_service_test)], check=True)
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
