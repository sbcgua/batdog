"""Exercise the real PowerShell wrapper without a container runtime or SDK."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parent.parent


@unittest.skipUnless(os.name == "nt" and shutil.which("powershell.exe"), "Requires Windows PowerShell")
class BuildScriptTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        (ROOT / "build").mkdir(exist_ok=True)

    def run_build(self, directory, exit_code, artifacts=True):
        root = Path(directory)
        tools = root / "tools"
        tools.mkdir(exist_ok=True)
        for name in ("build.ps1", "toolchain.json", "idf-image.lock.json"):
            shutil.copyfile(ROOT / "tools" / name, tools / name)
        board = json.loads((tools / "toolchain.json").read_text())["board"]
        build = root / "build" / board
        build.mkdir(parents=True, exist_ok=True)
        if artifacts:
            (build / "flasher_args.json").write_text("{}")
        (root / "wslc.cmd").write_text(
            f"@echo off\necho compiler stdout\necho compiler stderr 1>&2\nexit /b {exit_code}\n"
        )
        env = dict(os.environ, PATH=str(root) + os.pathsep + os.environ["PATH"])
        result = subprocess.run(
            [
                "powershell.exe",
                "-NoProfile",
                "-ExecutionPolicy",
                "RemoteSigned",
                "-File",
                str(tools / "build.ps1"),
            ],
            cwd=root,
            env=env,
            capture_output=True,
            text=True,
            timeout=30,
        )
        raw = (build / "build.log").read_bytes()
        log = raw.decode("utf-16" if raw.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig")
        return result, log

    def test_success_includes_stderr_and_replaces_previous_log(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as directory:
            result, log = self.run_build(directory, 0)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            for text in ("compiler stdout", "compiler stderr", "Build complete:"):
                self.assertIn(text, result.stdout)
                self.assertIn(text, log)
            path = Path(directory) / "build" / "ttgo-t8" / "build.log"
            with path.open("ab") as stream:
                stream.write(b"previous-attempt-marker")
            result, log = self.run_build(directory, 0)
            self.assertEqual(result.returncode, 0)
            self.assertNotIn("previous-attempt-marker", log)

    def test_failure_keeps_output_and_nonzero_exit(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as directory:
            result, log = self.run_build(directory, 7)
            self.assertNotEqual(result.returncode, 0)
            for text in ("compiler stdout", "compiler stderr", "failed with exit code 7"):
                self.assertIn(text, result.stdout)
                self.assertIn(text, log)
            self.assertNotIn("Build complete:", log)

    def test_missing_artifacts_still_fails_and_is_logged(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as directory:
            result, log = self.run_build(directory, 0, artifacts=False)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("cannot see the expected build artifacts", log)


if __name__ == "__main__":
    unittest.main()
