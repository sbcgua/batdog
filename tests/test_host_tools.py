"""Host tests for artifact path validation and fragmented/noisy serial replies."""

from contextlib import nullcontext
import importlib.util
import json
from pathlib import Path
import tempfile
import time
from types import SimpleNamespace
import unittest
from unittest.mock import patch

MODULE = Path(__file__).resolve().parents[1] / "tools/device.py"
SPEC = importlib.util.spec_from_file_location("device", MODULE)
device = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(device)


class FlashPlanTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.build = Path(self.temp.name) / "build with spaces"
        self.build.mkdir()
        (self.build / "app.bin").write_bytes(b"firmware")
        self.metadata = {
            "extra_esptool_args": {"chip": "esp32"},
            "flash_settings": {"flash_mode": "dio", "flash_freq": "40m", "flash_size": "4MB"},
            "flash_files": {"0x20000": "app.bin"},
        }

    def arguments(self):
        (self.build / "flasher_args.json").write_text(json.dumps(self.metadata))
        return device.flash_arguments(self.build, "COM4", 460800)

    def test_generated_metadata_becomes_absolute_native_path(self):
        args = self.arguments()
        # A Windows temp directory can use an 8.3 alias for the same absolute path.
        self.assertEqual(args[-2:], ["0x20000", str((self.build / "app.bin").resolve())])
        self.assertIn("write-flash", args)

    def test_missing_image_fails_before_esptool_runs(self):
        self.metadata["flash_files"] = {"0x20000": "missing.bin"}
        with self.assertRaises(FileNotFoundError):
            self.arguments()

    def test_image_outside_build_directory_is_rejected(self):
        (self.build.parent / "outside.bin").write_bytes(b"outside")
        self.metadata["flash_files"] = {"0x20000": "../outside.bin"}
        with self.assertRaises(ValueError):
            self.arguments()

    def test_wrong_target_is_rejected(self):
        self.metadata["extra_esptool_args"]["chip"] = "esp32c3"
        with self.assertRaises(ValueError):
            self.arguments()

    def test_image_past_flash_limit_is_rejected(self):
        self.metadata["flash_files"] = {"0x400000": "app.bin"}
        with self.assertRaises(ValueError):
            self.arguments()

    def test_overlap_is_rejected(self):
        self.metadata["flash_files"] = {"0x20000": "app.bin", "0x20001": "app.bin"}
        with self.assertRaises(ValueError):
            self.arguments()


class FakeSerial:
    def __init__(self, chunks):
        self.chunks = list(chunks)
        self.written = b""

    @property
    def in_waiting(self):
        return len(self.chunks[0]) if self.chunks else 0

    def read(self, size):
        if not self.chunks:
            return b""
        data = self.chunks[0][:size]
        self.chunks[0] = self.chunks[0][size:]
        if not self.chunks[0]:
            self.chunks.pop(0)
        return data

    def write(self, data):
        self.written += data

    def flush(self):
        pass


class MemoryTranscript:
    def __init__(self):
        self.records = []

    def record(self, direction, line):
        self.records.append((direction, line))


class SerialTests(unittest.TestCase):
    def test_fragmented_reply_with_boot_noise_and_stale_token(self):
        serial = FakeSerial([b"I (10) boot\r\npo", b"ng old\npong ne", b"w\r\n"])
        log = MemoryTranscript()
        session = device.SerialSession(serial, log)
        self.assertEqual(session.request("ping new", "pong new"), "pong new")
        self.assertEqual(serial.written, b"ping new\n")
        self.assertIn(("RX", "pong old"), log.records)

    def test_matching_prefix_is_not_a_successful_reply(self):
        session = device.SerialSession(FakeSerial([b"pong expected-extra\n"]), MemoryTranscript())
        with self.assertRaises(TimeoutError):
            session.request("ping expected", "pong expected", timeout=0.01)

    def test_line_buffer_is_bounded(self):
        serial = FakeSerial([b"x" * (device.MAX_LINE_BYTES + 1)])
        with self.assertRaises(ValueError):
            device.SerialSession(serial, MemoryTranscript()).line_until(time.monotonic() + 1)

    def test_timeout_is_an_error_not_success(self):
        with self.assertRaises(TimeoutError):
            device.SerialSession(FakeSerial([]), MemoryTranscript()).request("ping", "pong", timeout=0.01)

    @patch.object(device.secrets, "token_hex", return_value="testtoken")
    def test_ble_scan_collects_devices_and_checks_uart_during_scan(self, _token):
        serial = FakeSerial(
            [
                b'ble accepted\npong ble-live-testtoken\n',
                b'ble_device {"index":1,"name":"R-12100-test","candidate":true}\n',
                b'ble_result {"operation":"scan","status":"ok"}\n',
            ]
        )
        result = device.ble_operation(device.SerialSession(serial, MemoryTranscript()), "ble scan", 1)
        self.assertTrue(result["serial_responsive"])
        self.assertEqual(result["devices"][0]["name"], "R-12100-test")
        self.assertEqual(serial.written, b"ble scan\nping ble-live-testtoken\n")

    @patch.object(device.secrets, "token_hex", return_value="testtoken")
    def test_ble_immediate_completion_before_acceptance_and_pong(self, _token):
        serial = FakeSerial(
            [
                b'ble_result {"operation":"read","status":"error","error":"scan_index_not_found"}\n',
                b'ble accepted\npong ble-live-testtoken\n',
            ]
        )
        result = device.ble_operation(device.SerialSession(serial, MemoryTranscript()), "ble read 1", 1)
        self.assertEqual(result["result"]["error"], "scan_index_not_found")
        self.assertTrue(result["serial_responsive"])

    @patch.object(device.secrets, "token_hex", return_value="testtoken")
    def test_ble_preserves_raw_frame_and_provisional_sample(self, _token):
        serial = FakeSerial(
            [
                b'pong ble-live-testtoken\nble_rx {"hex":"0000"}\n',
                b'ble_frame {"hex":"000064","bytes":3}\n',
                b'battery_sample {"soc_pct":75}\n',
                b'ble_result {"operation":"read","status":"ok"}\n',
            ]
        )
        result = device.ble_operation(device.SerialSession(serial, MemoryTranscript()), "ble read 1", 1)
        self.assertEqual(result["frames"][0]["hex"], "000064")
        self.assertEqual(result["samples"][0]["soc_pct"], 75)

    @patch.object(device.secrets, "token_hex", return_value="testtoken")
    def test_ble_busy_rejection_does_not_wait_for_a_completion(self, _token):
        serial = FakeSerial([b'error ble_busy\n'])
        with self.assertRaisesRegex(RuntimeError, "ble_busy"):
            device.ble_operation(device.SerialSession(serial, MemoryTranscript()), "ble scan", 1)

    @patch.object(device.secrets, "token_hex", return_value="testtoken")
    def test_ble_capture_repeats_after_connect_failure_but_stops_on_cleanup_failure(self, _token):
        serial = FakeSerial(
            [
                b"pong sync-testtoken\n",
                b"ble accepted\npong ble-live-testtoken\n",
                b'ble_result {"operation":"read","status":"error","error":"connect_failed"}\n',
                b"ble accepted\npong ble-live-testtoken\n",
                b'ble_result {"operation":"read","status":"error",'
                b'"error":"disconnect_cleanup_failed_reboot_required"}\n',
                b"error unexpected_third_read\n",
            ]
        )
        args = SimpleNamespace(port="fake", command="ble-read", index=1, repeat=3)
        with tempfile.TemporaryDirectory() as directory, patch.object(
            device, "open_serial", return_value=nullcontext(serial)
        ):
            path = Path(directory) / "capture.json"
            self.assertFalse(device.ble_capture(args, MemoryTranscript(), path))
            attempts = json.loads(path.read_text())["attempts"]
        self.assertEqual(serial.written.count(b"ble read 1\n"), 2)
        self.assertEqual(
            [attempt["result"]["error"] for attempt in attempts],
            ["connect_failed", "disconnect_cleanup_failed_reboot_required"],
        )

    @patch.object(device.secrets, "token_hex", return_value="testtoken")
    def test_ble_capture_keeps_finished_read_if_next_submission_is_rejected(self, _token):
        serial = FakeSerial(
            [
                b"pong sync-testtoken\n",
                b"ble accepted\npong ble-live-testtoken\n",
                b'battery_sample {"soc_pct":75}\nble_result {"operation":"read","status":"ok"}\n',
                b"error ble_busy\n",
            ]
        )
        args = SimpleNamespace(port="fake", command="ble-read", index=1, repeat=2)
        with tempfile.TemporaryDirectory() as directory, patch.object(
            device, "open_serial", return_value=nullcontext(serial)
        ):
            path = Path(directory) / "capture.json"
            with self.assertRaisesRegex(RuntimeError, "ble_busy"):
                device.ble_capture(args, MemoryTranscript(), path)
            attempts = json.loads(path.read_text())["attempts"]
        self.assertEqual(len(attempts), 1)
        self.assertEqual(attempts[0]["samples"], [{"soc_pct": 75}])
        self.assertEqual(attempts[0]["result"]["status"], "ok")


if __name__ == "__main__":
    unittest.main()
