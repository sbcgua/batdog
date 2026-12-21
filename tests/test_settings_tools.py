import argparse
import io
import json
import unittest
from unittest.mock import patch
from tools import settings


class SettingsTests(unittest.TestCase):
    def test_status_preserves_unavailable_capacity_for_repair(self):
        battery = {
            "id": "020000000001-0",
            "nominal_capacity_ah": None,
            "capacity_error": "invalid_saved_capacity_not_erased",
        }
        with patch.object(settings, "open_serial") as open_serial, patch.object(
            settings, "synchronize"
        ), patch("sys.stdout", new_callable=io.StringIO) as output:
            port = open_serial.return_value.__enter__.return_value
            port.in_waiting = 512
            port.read.side_effect = [
                b"network_status {}\n",
                b"monitor_capacities " + json.dumps({"batteries": [battery]}).encode() + b"\n",
            ]
            self.assertEqual(settings.main(["status"]), 0)
        self.assertEqual(json.loads(output.getvalue())["batteries"], [battery])

    def test_no_uart_command_injection_or_invalid_names(self):
        for value in ("", "batdog.local", "bad name", "bad\nreboot", "-bad", "bad-", "BadDog", "a" * 64):
            with self.assertRaises(ValueError):
                settings.host(value, single=True)
        for value in ("192.168.1.1", "time.example.org", "router"):
            self.assertEqual(settings.host(value), value)
        self.assertEqual(settings.host("batdog-2", single=True), "batdog-2")

    def test_capacity_uses_identity_and_bounded_finite_value(self):
        args = argparse.Namespace(action="capacity", battery="020000000001-0", ah=50.0)
        self.assertEqual(
            settings.operation(args), ("monitor capacity 020000000001-0 50.000", "monitor_capacity saved")
        )
        for ah in (0, -1, 1001, float("nan"), float("inf")):
            args.ah = ah
            with self.assertRaises(ValueError):
                settings.operation(args)
        args.ah = 100
        args.battery = "020000000001-0\nreboot"
        with self.assertRaises(ValueError):
            settings.operation(args)

    def test_fixed_error_does_not_echo_device_input(self):
        class Session:
            def send(self, command):
                pass

            def wait_for(self, predicate, timeout):
                self.assertion = predicate("error private-data")
                return "error private-data"

        with self.assertRaisesRegex(ValueError, "Firmware rejected") as result:
            settings.exchange(Session(), "network status", "network_status ")
        self.assertNotIn("private-data", str(result.exception))


if __name__ == "__main__":
    unittest.main()
