"""Verify native test commands without requiring a compiler or ESP-IDF on Windows."""

import contextlib
import io
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from tools import native_tests

ROOT = Path(__file__).resolve().parent.parent


class NativeRunnerTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.build = Path(directory.name) / "native tests"
        self.sdk = Path(directory.name) / "sdk"

    def run_suites(self):
        with patch.object(native_tests.shutil, "which", return_value="c++"):
            with contextlib.redirect_stdout(io.StringIO()):
                native_tests.run_native_tests(ROOT, self.sdk, self.build)

    @patch.object(native_tests.subprocess, "run")
    def test_compile_and_execute_every_suite(self, run):
        self.run_suites()
        commands = [call.args[0] for call in run.call_args_list]
        self.assertTrue(all(call.kwargs["check"] for call in run.call_args_list))
        cjson = self.sdk / "components/json/cJSON"
        obj = self.build / "http_test_cjson.o"
        self.assertEqual(commands[0], ["cc", "-I", cjson, "-c", cjson / "cJSON.c", "-o", obj])

        expected = list((ROOT / "tests").glob("*_test.cpp"))
        self.assertEqual(len(commands), 1 + 2 * len(expected))
        self.assertCountEqual([command[-1].name for command in commands[1::2]], [p.stem for p in expected])
        for compile_command, execute in zip(commands[1::2], commands[2::2]):
            binary = compile_command[-1]
            with self.subTest(suite=binary.name):
                self.assertEqual(compile_command[:5], ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror"])
                self.assertEqual(compile_command[-2:], ["-o", self.build / binary.name])
                self.assertIn(ROOT / "tests" / f"{binary.name}.cpp", compile_command)
                expected_args = [binary]
                if binary.name == "http_resources_test":
                    expected_args.append(self.build / "browser-readings.jsonl")
                self.assertEqual(execute, expected_args)
                self.assertEqual("-O2" in compile_command, binary.name == "http_resources_test")
                uses_json = binary.name in {
                    "battery_ble_test",
                    "web_server_test",
                    "monitor_service_test",
                    "http_resources_test",
                }
                self.assertEqual(cjson in compile_command, uses_json)
                self.assertEqual(obj in compile_command, uses_json)

    def test_stop_immediately_on_compile_or_execution_failure(self):
        for step, stage in enumerate(("cJSON", "C++", "test")):
            with self.subTest(stage=stage):
                failure = subprocess.CalledProcessError(1, stage)
                results = [None] * step + [failure]
                with patch.object(native_tests.subprocess, "run", side_effect=results) as run:
                    with self.assertRaises(subprocess.CalledProcessError):
                        self.run_suites()
                    self.assertEqual(run.call_count, step + 1)
