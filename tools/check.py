"""Run the full Windows development checks or host-only checks on Windows or Linux."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
import sysconfig

ROOT = Path(__file__).resolve().parent.parent


def run(*args):
    print("+", *args, flush=True)
    subprocess.run(args, cwd=ROOT, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--host-only", action="store_true", help="skip Edge and the SSH build")
    mode.add_argument("--format", action="store_true", help="format source and test files, then exit")
    args = parser.parse_args()
    # Use the tools installed beside the selected Python, even without venv activation.
    formatter = shutil.which("clang-format", path=sysconfig.get_path("scripts"))
    npm = shutil.which("npm.cmd" if sys.platform == "win32" else "npm")
    if not formatter or not npm:
        parser.error("Install the development tools in docs/DEVELOPMENT.md first.")

    sources = sorted(
        path.relative_to(ROOT)
        for directory in ("main", "tests")
        for path in (ROOT / directory).rglob("*")
        if path.suffix in {".cpp", ".hpp", ".h"}
    )
    if args.format:
        run(formatter, "-i", *sources)
        run(sys.executable, "-m", "ruff", "format", "tools", "tests")
        run(npm, "run", "format")
        return

    run(formatter, "--dry-run", "--Werror", *sources)
    run(sys.executable, "-m", "ruff", "format", "--check", "tools", "tests")
    run(sys.executable, "-m", "ruff", "check", "tools", "tests")
    run(npm, "run", "format:check")
    run(npm, "run", "lint")
    run(sys.executable, "-B", "-m", "unittest", "discover", "-s", "tests", "-v")
    run("node", "tests/dev_server_test.mjs")
    if not args.host_only:
        run(sys.executable, "-B", "tools/ssh_builder.py", "build")
        board = json.loads((ROOT / "tools/toolchain.json").read_text())["board"]
        run("node", "tests/web_smoke.mjs", ROOT / "build" / board / "browser-readings.jsonl")


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as error:
        sys.exit(error.returncode)
