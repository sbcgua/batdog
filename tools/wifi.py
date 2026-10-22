"""Private USB Wi-Fi provisioning; credentials never enter argv or transcripts."""
from __future__ import annotations

import argparse
import base64
import getpass
import json
import secrets
import sys
import time
import warnings

try:
    from .device import SerialSession, open_serial, synchronize
except ImportError:
    from device import SerialSession, open_serial, synchronize


class PrivateTranscript:
    """Suppress raw RX and TX, including unexpected echoes from a device."""

    def record(self, direction, line):
        pass


class WifiError(ValueError):
    """A fixed public diagnostic that does not contain credential/device input."""


def validate_credentials(ssid: str, password: str) -> tuple[bytes, bytes]:
    network = ssid.encode("utf-8")
    secret = password.encode("utf-8")
    if not 1 <= len(network) <= 32 or b"\0" in network:
        raise WifiError("SSID must contain 1–32 UTF-8 bytes without NUL")
    if b"\0" in secret or not (8 <= len(secret) <= 63 or
            len(secret) == 64 and all(c in b"0123456789abcdefABCDEF" for c in secret)):
        raise WifiError("WPA2/WPA3 password must contain 8–63 UTF-8 bytes, or a 64-digit hexadecimal PSK")
    return network, secret


def hidden_password() -> str:
    # getpass can otherwise fall back to echoing stdin in a redirected terminal.
    with warnings.catch_warnings():
        warnings.simplefilter("error", getpass.GetPassWarning)
        try:
            return getpass.getpass("Wi-Fi password (hidden): ")
        except getpass.GetPassWarning:
            raise WifiError("Hidden input unavailable; run this helper in an interactive Windows terminal") from None


def response(session: SerialSession, prefix: str, timeout=10) -> str:
    line = session.wait_for(lambda text: (text.startswith(prefix) if prefix.endswith(" ") else text == prefix)
                            or text.startswith("error "), timeout)
    if line.startswith("error "):
        # Never reflect an arbitrary firmware error/echo into host output.
        raise WifiError("Firmware rejected the Wi-Fi operation; retry or inspect wifi status")
    return line


def configure(session: SerialSession, ssid: str, password: str) -> None:
    network, secret = validate_credentials(ssid, password)
    token = secrets.token_hex(6)
    try:
        session.send(f"wifi setup {token}")
        response(session, f"wifi_ssid_ready {token}")
        session.send(f"wifi ssid {token} {base64.b64encode(network).decode('ascii')}")
        response(session, f"wifi_password_ready {token}")
        session.send(f"wifi password {token} {base64.b64encode(secret).decode('ascii')}")
        # Completion can precede the UART command's accepted acknowledgement.
        result = response(session, f"wifi_result {token} ")
        if result != f"wifi_result {token} saved":
            raise WifiError("Wi-Fi configuration was not applied successfully; inspect wifi status")
    except BaseException:
        try:
            session.send(f"wifi cancel {token}")
        except Exception:
            pass
        raise
    finally:
        # Python strings/bytes are immutable; do not promise forensic erasure.
        del network, secret


def status(session: SerialSession) -> dict:
    session.send("wifi status")
    line = response(session, "wifi_status ")
    try:
        data = json.loads(line[len("wifi_status "):])
        if not isinstance(data, dict) or not isinstance(data.get("state"), str):
            raise ValueError
        return data
    except (ValueError, TypeError):
        raise WifiError("Invalid Wi-Fi status response") from None


def forget(session: SerialSession) -> None:
    token = secrets.token_hex(6)
    session.send(f"wifi forget {token}")
    if response(session, f"wifi_result {token} ") != f"wifi_result {token} forgotten":
        raise WifiError("Wi-Fi removal did not finish successfully; inspect wifi status")


def wait_connected(session: SerialSession, timeout: float) -> dict:
    deadline = time.monotonic() + timeout
    while True:
        current = status(session)
        if current.get("state") == "connected" or time.monotonic() >= deadline:
            return current
        time.sleep(0.5)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("setup", "status", "forget"))
    parser.add_argument("--port", default="COM4")
    parser.add_argument("--wait", type=float, default=30, help="Connection wait after setup, 0–120 seconds")
    args = parser.parse_args(argv)
    if not 0 <= args.wait <= 120:
        parser.error("wait must be 0–120 seconds")
    try:
        if args.command == "setup":
            ssid = input("Wi-Fi SSID: ")
            password = hidden_password()
            validate_credentials(ssid, password)
        with open_serial(args.port) as connection:
            session = SerialSession(connection, PrivateTranscript())
            synchronize(session)
            if args.command == "setup":
                configure(session, ssid, password)
                del password
                print("Wi-Fi credentials saved. Waiting for a connection...", flush=True)
                current = wait_connected(session, args.wait)
            elif args.command == "forget":
                forget(session)
                print("Saved Wi-Fi configuration removed.", flush=True)
                current = status(session)
            else:
                current = status(session)
        # Print only selected public fields, never raw device traffic.
        print(json.dumps({key: current.get(key) for key in
                          ("available", "configured", "state", "ip", "disconnect_reason", "retry_in_s")}, indent=2))
        if args.command == "setup" and current.get("state") != "connected":
            print("Connection is pending; the ESP32 will retry. Credentials remain saved.", flush=True)
            return 1
        return 0
    except KeyboardInterrupt:
        print("Wi-Fi operation cancelled.", file=sys.stderr)
        return 130
    except Exception as error:
        # These helpers deliberately raise fixed, non-secret diagnostic messages.
        if isinstance(error, WifiError):
            print(str(error), file=sys.stderr)
        else:
            print(f"Wi-Fi operation failed ({type(error).__name__}); check the port and device.", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
