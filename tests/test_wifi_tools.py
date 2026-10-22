"""Provisioning privacy, wire bounds, and correlated asynchronous responses."""
import base64
import contextlib
import getpass
import io
import json
import unittest
from unittest.mock import patch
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
        session, port = self.session([
            f"wifi_ssid_ready {self.token}", f"wifi_password_ready {self.token}",
            f"wifi_result {self.token} saved", f"wifi accepted {self.token}",
        ])
        with patch.object(wifi.secrets, "token_hex", return_value=self.token):
            wifi.configure(session, "S" * 32, password)
        lines = port.written.decode().splitlines()
        self.assertTrue(all(len(line.encode()) <= 127 for line in lines))
        self.assertEqual(base64.b64decode(lines[2].split()[-1]), password.encode())

    def test_utf8_ssid_and_password_round_trip(self):
        session, port = self.session([
            f"wifi_ssid_ready {self.token}", f"wifi_password_ready {self.token}",
            f"wifi_result {self.token} saved",
        ])
        with patch.object(wifi.secrets, "token_hex", return_value=self.token):
            wifi.configure(session, "Мережа", "пароль-вісім")
        lines = port.written.decode().splitlines()
        self.assertEqual(base64.b64decode(lines[1].split()[-1]).decode(), "Мережа")
        self.assertEqual(base64.b64decode(lines[2].split()[-1]).decode(), "пароль-вісім")

    def test_validation_counts_bytes_and_rejects_nul_and_invalid_psk(self):
        for ssid, password in [("x" * 33, "valid-pass"), ("я" * 17, "valid-pass"),
                               ("", "valid-pass"), ("x\0y", "valid-pass"),
                               ("ok", "short"), ("ok", "g" * 64), ("ok", "p" * 65),
                               ("ok", "pass\0word")]:
            with self.subTest(ssid_length=len(ssid), password_length=len(password)):
                with self.assertRaises(wifi.WifiError):
                    wifi.validate_credentials(ssid, password)

    def test_raw_echoes_and_error_payload_never_enter_output(self):
        password = "DoNotPrintMe!"
        encoded = base64.b64encode(password.encode()).decode()
        session, _ = self.session([
            password, encoded, f"wifi_ssid_ready {self.token}",
            f"wifi_password_ready {self.token}", f"error {password}",
        ])
        output = io.StringIO()
        with patch.object(wifi.secrets, "token_hex", return_value=self.token), \
             contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            with self.assertRaises(wifi.WifiError) as error:
                wifi.configure(session, "network", password)
        self.assertNotIn(password, output.getvalue() + str(error.exception))
        self.assertNotIn(encoded, output.getvalue() + str(error.exception))

    def test_old_token_and_partial_token_cannot_confirm_setup(self):
        session, _ = self.session([
            f"wifi_ssid_ready {self.token}extra", "wifi_ssid_ready 000000000000",
            f"wifi_ssid_ready {self.token}", f"wifi_password_ready {self.token}",
            f"wifi_result {self.token} saved",
        ])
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
        session, port = self.session([
            "wifi_result 000000000000 forgotten", f"wifi_result {self.token} forgotten",
        ])
        with patch.object(wifi.secrets, "token_hex", return_value=self.token):
            wifi.forget(session)
        self.assertEqual(port.written, f"wifi forget {self.token}\n".encode())

    def test_status_can_be_unconfigured_and_has_no_password(self):
        expected = {"available": True, "configured": False, "state": "unconfigured", "ip": ""}
        session, _ = self.session(["wifi_status " + json.dumps(expected)])
        self.assertEqual(wifi.status(session), expected)

    def test_main_does_not_print_arbitrary_exception_with_secret(self):
        output = io.StringIO()
        with patch.object(wifi, "open_serial", side_effect=ValueError("a-secret")), \
             contextlib.redirect_stderr(output):
            self.assertEqual(wifi.main(["status"]), 1)
        self.assertNotIn("a-secret", output.getvalue())


if __name__ == "__main__":
    unittest.main()
