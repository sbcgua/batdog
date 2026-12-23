"""Compile and run native suites in the pinned ESP-IDF image, without building firmware."""

import os
import shutil
import subprocess
from pathlib import Path


def run_native_tests(root: Path, sdk: Path, build: Path):
    compiler = shutil.which("c++")
    if not compiler:
        raise RuntimeError("Native tests require a host C++ compiler in the ESP-IDF image")
    build.mkdir(parents=True, exist_ok=True)
    main = root / "main"
    tests = root / "tests"
    stubs = tests / "http_stubs"
    cjson = sdk / "components/json/cJSON"
    cjson_object = build / "http_test_cjson.o"
    monitor_sources = ("monitor_core.cpp", "monitor_storage.cpp", "monitor_json.cpp")
    monitor_flags = ("-DBATDOG_MONITOR_HOST_TEST",)

    # Suite name, include paths in search order, extra production sources, extra flags.
    # Some fixtures include the implementation directly to substitute SDK calls.
    suites = (
        ("redodo_protocol", (main,), ("redodo_protocol.cpp",), ()),
        ("monitor_core", (main,), ("monitor_core.cpp",), ()),
        ("battery_analytics", (main,), (), ()),
        ("network_services", (main, tests), (), ()),
        (
            "battery_ble",
            (main, tests, cjson),
            ("redodo_protocol.cpp", "battery_discovery.cpp", "battery_diagnostics.cpp"),
            ("-DBATDOG_BLE_HOST_TEST",),
        ),
        ("web_server", (stubs, cjson, main), ("web_server.cpp", "monitor_core.cpp"), ()),
        ("monitor_service", (main, tests, cjson), monitor_sources, monitor_flags),
        (
            "http_resources",
            (stubs, cjson, main, tests),
            (*monitor_sources, "web_server.cpp"),
            (*monitor_flags, "-O2"),
        ),
        ("ota_policy", (main,), (), ()),
        ("ota_service", (main, tests), (), ()),
    )
    # Build the SDK's cJSON as C once and link it only into suites that use it.
    subprocess.run(["cc", "-I", cjson, "-c", cjson / "cJSON.c", "-o", cjson_object], check=True)
    for name, includes, sources, flags in suites:
        print(f"Native test: {name}", flush=True)
        executable = build / f"{name}_test"
        command = [compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", *flags]
        for path in includes:
            command.extend(["-I", path])
        command.extend(main / file for file in sources)
        command.append(tests / f"{name}_test.cpp")
        if cjson in includes:
            command.append(cjson_object)
        subprocess.run([*command, "-o", executable], check=True)
        args = [executable]
        if name == "http_resources":
            args.append(build / "browser-readings.jsonl")
        subprocess.run(args, check=True)


if __name__ == "__main__":
    project = Path(__file__).resolve().parent.parent
    run_native_tests(project, Path(os.environ["IDF_PATH"]), project / "build/native")
