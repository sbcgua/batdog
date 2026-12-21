"""Provisioning privacy, wire bounds, and correlated asynchronous responses."""

import base64
import contextlib
import getpass
import io
import json
import unittest
from unittest.mock import Mock, patch
import warnings

from tools import wifi


class Serial:
    def __init__(self, lines):
        self.incoming = bytearray(("\n".join(lines) + "\n").encode())
        self.written = bytearray()

    @property
    def in_waiting(self):
        return len(self.incoming)

    def read(self, size):
        value = bytes(self.incoming[:size])
        del self.incoming[:size]
        return value

    def write(self, data):
        self.written.extend(data)

    def flush(self):
        pass

    def __enter__(self):
        return self

    def __exit__(self, *args):
        pass


class WifiTests(unittest.TestCase):
    token = "012345abcdef"

    def session(self, lines):
        port = Serial(lines)
        return wifi.SerialSession(port, wifi.PrivateTranscript()), port

    def test_maximum_credentials_fit_existing_uart_line_limit(self):
        password = "a" * 64  # Valid raw PSK, largest supported input.
        session, port = self.session(
            [
                f"wifi_ssid_ready {self.token}",
                f"wifi_password_ready {self.token}",
                f"wifi_result {self.token} saved",
                f"wifi accepted {self.token}",
            ]
        )
        with patch.object(wifi.secrets, "token_hex", return_value=self.token):
            wifi.configure(session, "S" * 32, password)
        lines = port.written.decode().splitlines()
        self.assertTrue(all(len(line.encode()) <= 127 for line in lines))
        self.assertEqual(base64.b64decode(lines[2].split()[-1]), password.encode())

    def test_utf8_ssid_and_password_round_trip(self):
        session, port = self.session(
            [
                f"wifi_ssid_ready {self.token}",
                f"wifi_password_ready {self.token}",
                f"wifi_result {self.token} saved",
            ]
        )
        with patch.object(wifi.secrets, "token_hex", return_value=self.token):
            wifi.configure(session, "Мережа", "пароль-вісім")
        lines = port.written.decode().splitlines()
        self.assertEqual(base64.b64decode(lines[1].split()[-1]).decode(), "Мережа")
        self.assertEqual(base64.b64decode(lines[2].split()[-1]).decode(), "пароль-вісім")

    def test_validation_counts_bytes_and_rejects_nul_and_invalid_psk(self):
        for ssid, password in [
            ("x" * 33, "valid-pass"),
            ("я" * 17, "valid-pass"),
            ("", "valid-pass"),
            ("x\0y", "valid-pass"),
            ("ok", "short"),
            ("ok", "g" * 64),
            ("ok", "p" * 65),
            ("ok", "pass\0word"),
        ]:
            with self.subTest(ssid_length=len(ssid), password_length=len(password)):
                with self.assertRaises(wifi.WifiError):
                    wifi.validate_credentials(ssid, password)

    def test_raw_echoes_and_error_payload_never_enter_output(self):
        password = "DoNotPrintMe!"
        encoded = base64.b64encode(password.encode()).decode()
        session, _ = self.session(
            [
                password,
                encoded,
                f"wifi_ssid_ready {self.token}",
                f"wifi_password_ready {self.token}",
                f"error {password}",
            ]
        )
        output = io.StringIO()
        with patch.object(wifi.secrets, "token_hex", return_value=self.token), contextlib.redirect_stdout(
            output
        ), contextlib.redirect_stderr(output):
            with self.assertRaises(wifi.WifiError) as error:
                wifi.configure(session, "network", password)
        self.assertNotIn(password, output.getvalue() + str(error.exception))
        self.assertNotIn(encoded, output.getvalue() + str(error.exception))

    def test_old_token_and_partial_token_cannot_confirm_setup(self):
        session, _ = self.session(
            [
                f"wifi_ssid_ready {self.token}extra",
                "wifi_ssid_ready 000000000000",
                f"wifi_ssid_ready {self.token}",
                f"wifi_password_ready {self.token}",
                f"wifi_result {self.token} saved",
            ]
        )
        with patch.object(wifi.secrets, "token_hex", return_value=self.token):
            wifi.configure(session, "network", "password8")
        self.assertFalse(session.buffer)

    def test_staging_error_sends_cancel_and_never_sends_password(self):
        session, port = self.session([f"wifi_ssid_ready {self.token}", "error invalid_setup"])
        with patch.object(wifi.secrets, "token_hex", return_value=self.token):
            with self.assertRaises(wifi.WifiError):
                wifi.configure(session, "network", "password8")
        self.assertNotIn(b"wifi password", port.written)
        self.assertTrue(port.written.endswith(f"wifi cancel {self.token}\n".encode()))

    def test_hidden_input_refuses_getpass_fallback(self):
        def fallback(*args):
            warnings.warn("No hidden terminal", getpass.GetPassWarning)
            self.fail("Echoing fallback must not be reached")

        with patch.object(wifi.getpass, "getpass", side_effect=fallback):
            with self.assertRaisesRegex(wifi.WifiError, "Hidden input unavailable"):
                wifi.hidden_password()

    def test_forget_uses_correlated_result(self):
        session, port = self.session(
            [
                "wifi_result 000000000000 forgotten",
                f"wifi_result {self.token} forgotten",
            ]
        )
        with patch.object(wifi.secrets, "token_hex", return_value=self.token):
            wifi.forget(session)
        self.assertEqual(port.written, f"wifi forget {self.token}\n".encode())

    def test_status_can_be_unconfigured_and_has_no_password(self):
        expected = {"available": True, "configured": False, "state": "unconfigured", "ip": ""}
        session, _ = self.session(["wifi_status " + json.dumps(expected)])
        self.assertEqual(wifi.status(session), expected)

    def test_main_does_not_print_arbitrary_exception_with_secret(self):
        output = io.StringIO()
        with patch.object(
            wifi, "open_serial", side_effect=ValueError("a-secret")
        ), contextlib.redirect_stderr(output):
            self.assertEqual(wifi.main(["status"]), 1)
        self.assertNotIn("a-secret", output.getvalue())


class RecoveryTests(unittest.TestCase):
    password = "VerifiedSecret-123"
    connected = {"state": "connected", "ssid": "private-network", "configured": True, "ip": "192.0.2.1"}

    def run_check(self, *, statuses, waits=None, configure_effect=None, interrupted=None):
        output = io.StringIO()
        session = Mock()
        with patch.object(wifi, "status", side_effect=statuses), patch.object(
            wifi, "configure", side_effect=configure_effect
        ) as configure, patch.object(
            wifi, "wait_connected", side_effect=waits or [self.connected, self.connected]
        ), patch.object(wifi.time, "monotonic", side_effect=[0, 31]), contextlib.redirect_stdout(output):
            if interrupted:
                with self.assertRaises(interrupted):
                    wifi.check_recovery(session, self.password, 30)
                current = None
            else:
                current = wifi.check_recovery(session, self.password, 30)
        calls = configure.call_args_list
        self.assertNotIn(self.password, output.getvalue())
        self.assertNotIn(self.connected['ssid'], output.getvalue())
        if len(calls) >= 2:
            self.assertNotIn(calls[1].args[2], output.getvalue())
        return current, calls, session, output.getvalue()

    def test_authentication_failure_restores_verified_password_and_checks_serial(self):
        current, calls, session, output = self.run_check(
            statuses=[self.connected, {"state": "retrying", "disconnect_reason": 202}]
        )
        self.assertEqual(current, self.connected)
        self.assertEqual(len(calls), 3)
        self.assertEqual(calls[0].args[2], self.password)
        self.assertNotEqual(calls[1].args[2], self.password)
        self.assertEqual(calls[2].args[2], self.password)
        session.request.assert_called_once()
        self.assertIn("PASS:", output)

    def test_partial_bad_configuration_failure_still_restores(self):
        _, calls, _, output = self.run_check(
            statuses=[self.connected],
            configure_effect=[None, wifi.WifiError("partial application"), None],
            interrupted=wifi.WifiError,
        )
        self.assertEqual(len(calls), 3)
        self.assertEqual(calls[-1].args[2], self.password)
        self.assertIn("Working Wi-Fi connection restored", output)
        self.assertNotIn("PASS:", output)

    def test_no_access_point_is_not_reported_as_authentication_failure(self):
        _, calls, _, output = self.run_check(
            statuses=[self.connected, {"state": "retrying", "disconnect_reason": 201}],
            interrupted=wifi.WifiError,
        )
        self.assertEqual(calls[-1].args[2], self.password)
        self.assertIn("Working Wi-Fi connection restored", output)
        self.assertNotIn("PASS:", output)

    def test_ctrl_c_during_wrong_password_check_restores_before_exit(self):
        _, calls, _, output = self.run_check(
            statuses=[self.connected, KeyboardInterrupt()], interrupted=KeyboardInterrupt
        )
        self.assertEqual(calls[-1].args[2], self.password)
        self.assertIn("Working Wi-Fi connection restored", output)

    def test_initially_disconnected_device_is_not_reconfigured(self):
        _, calls, _, _ = self.run_check(statuses=[{"state": "retrying"}], interrupted=wifi.WifiError)
        self.assertFalse(calls)

    def test_unverified_working_password_prevents_deliberate_bad_password_test(self):
        _, calls, _, output = self.run_check(
            statuses=[self.connected], waits=[{"state": "retrying"}], interrupted=wifi.WifiError
        )
        self.assertEqual(len(calls), 1)
        self.assertEqual(calls[0].args[2], self.password)
        self.assertNotIn("Testing a generated wrong password", output)

    def test_restore_timeout_cannot_report_pass(self):
        _, calls, _, output = self.run_check(
            statuses=[self.connected, {"state": "retrying", "disconnect_reason": 204}],
            waits=[self.connected, {"state": "retrying"}],
            interrupted=wifi.WifiError,
        )
        self.assertEqual(calls[-1].args[2], self.password)
        self.assertNotIn("PASS:", output)
        self.assertNotIn("Working Wi-Fi connection restored", output)


if __name__ == "__main__":
    unittest.main()
