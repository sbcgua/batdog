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
    if b"\0" in secret or not (
        8 <= len(secret) <= 63 or len(secret) == 64 and all(c in b"0123456789abcdefABCDEF" for c in secret)
    ):
        raise WifiError("WPA2/WPA3 password must contain 8–63 UTF-8 bytes, or a 64-digit hexadecimal PSK")
    return network, secret


def hidden_password() -> str:
    # getpass can otherwise fall back to echoing stdin in a redirected terminal.
    with warnings.catch_warnings():
        warnings.simplefilter("error", getpass.GetPassWarning)
        try:
            return getpass.getpass("Wi-Fi password (hidden): ")
        except getpass.GetPassWarning:
            raise WifiError(
                "Hidden input unavailable; run this helper in an interactive Windows terminal"
            ) from None


def response(session: SerialSession, prefix: str, timeout=10) -> str:
    line = session.wait_for(
        lambda text: (text.startswith(prefix) if prefix.endswith(" ") else text == prefix)
        or text.startswith("error "),
        timeout,
    )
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
        data = json.loads(line[len("wifi_status ") :])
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


def check_recovery(session: SerialSession, password: str, timeout: float) -> dict:
    """Exercise rejected credentials and restore verified working credentials."""
    initial = status(session)
    ssid = initial.get("ssid")
    if initial.get("state") != "connected" or not isinstance(ssid, str) or not ssid:
        raise WifiError("Recovery check requires an already connected ESP32")
    validate_credentials(ssid, password)
    # Verify the supplied password before deliberately interrupting connectivity.
    # A typo can itself disconnect the device; the user can always rerun setup.
    print("Verifying the supplied working password...", flush=True)
    configure(session, ssid, password)
    if wait_connected(session, timeout).get("state") != "connected":
        raise WifiError("Working password could not be verified; rerun setup with the correct password")
    wrong_password = "Batdog-check-" + secrets.token_hex(16)
    if wrong_password == password:
        wrong_password += "x"
    probes = 0
    try:
        print("Testing a generated wrong password; only this ESP32 disconnects temporarily...", flush=True)
        configure(session, ssid, wrong_password)
        deadline = time.monotonic() + timeout
        while True:
            current = status(session)
            token = "wifi-check-" + secrets.token_hex(6)
            session.request(f"ping {token}", f"pong {token}")
            probes += 1
            # ESP-IDF v5.5.6: 15=4-way handshake timeout, 202=auth failure,
            # 204=handshake timeout. Other failures do not establish this check.
            if current.get("state") != "connected" and current.get("disconnect_reason") in (15, 202, 204):
                print(
                    f"Authentication failure observed: reason={current['disconnect_reason']}; "
                    f"serial checks passed={probes}.",
                    flush=True,
                )
                break
            if time.monotonic() >= deadline:
                raise WifiError("An authentication failure was not observed within the check window")
            time.sleep(0.5)
    finally:
        # Also restore after rejection, timeout, partial application, or Ctrl+C.
        # Do not record raw RX/TX or include either password in diagnostics.
        print("Restoring the verified working credentials...", flush=True)
        configure(session, ssid, password)
        restored = wait_connected(session, timeout)
        if restored.get("state") != "connected":
            raise WifiError(
                "Working credentials were saved but reconnection is pending; inspect status or rerun setup"
            )
        print("Working Wi-Fi connection restored.", flush=True)
    print(
        "PASS: authentication failure, serial responsiveness, and credential replacement recovery.",
        flush=True,
    )
    return restored


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("setup", "status", "forget", "check-recovery"))
    parser.add_argument("--port", default="COM4")
    parser.add_argument("--wait", type=float, default=30, help="Connection/check wait, 0–120 seconds")
    args = parser.parse_args(argv)
    if not 0 <= args.wait <= 120:
        parser.error("wait must be 0–120 seconds")
    if args.command == "check-recovery" and args.wait < 1:
        parser.error("check-recovery requires wait of at least one second")
    try:
        if args.command == "setup":
            ssid = input("Wi-Fi SSID: ")
            password = hidden_password()
            validate_credentials(ssid, password)
        elif args.command == "check-recovery":
            print(
                "Enter the current working Wi-Fi password. This check temporarily replaces this ESP32's credentials.",
                flush=True,
            )
            password = hidden_password()
        with open_serial(args.port) as connection:
            session = SerialSession(connection, PrivateTranscript())
            synchronize(session)
            if args.command == "setup":
                configure(session, ssid, password)
                del password
                print("Wi-Fi credentials saved. Waiting for a connection...", flush=True)
                current = wait_connected(session, args.wait)
            elif args.command == "check-recovery":
                current = check_recovery(session, password, args.wait)
                del password
            elif args.command == "forget":
                forget(session)
                print("Saved Wi-Fi configuration removed.", flush=True)
                current = status(session)
            else:
                current = status(session)
        # Print only selected public fields, never raw device traffic.
        print(
            json.dumps(
                {
                    key: current.get(key)
                    for key in ("available", "configured", "state", "ip", "disconnect_reason", "retry_in_s")
                },
                indent=2,
            )
        )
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
            print(
                f"Wi-Fi operation failed ({type(error).__name__}); check the port and device.",
                file=sys.stderr,
            )
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
