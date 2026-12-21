"""USB settings for local naming, NTP and nominal battery capacities."""

from __future__ import annotations

import argparse
import json
import math
import re
import sys

try:
    from .device import SerialSession, open_serial, synchronize
    from .wifi import PrivateTranscript
except ImportError:
    from device import SerialSession, open_serial, synchronize
    from wifi import PrivateTranscript


def host(value: str, single: bool = False) -> str:
    pattern = r"[a-z0-9](?:[a-z0-9-]*[a-z0-9])?" if single else r"[a-zA-Z0-9](?:[a-zA-Z0-9-]*[a-zA-Z0-9])?"
    if (
        not 1 <= len(value) <= 63
        or any(not re.fullmatch(pattern, part) for part in value.split("."))
        or single
        and "." in value
    ):
        raise ValueError(
            "Use a hostname/IP up to 63 characters; device names use one lowercase label without .local"
        )
    return value


def operation(args) -> tuple[str, str]:
    if args.action == "hostname":
        return "network hostname " + host(args.value, single=True), "network_settings saved"
    if args.action == "ntp":
        return "network ntp " + host(args.value), "network_settings saved"
    if args.action == "capacity":
        if (
            not re.fullmatch(r"[0-9a-f]{12}-[01]", args.battery)
            or not math.isfinite(args.ah)
            or not 1 <= args.ah <= 1000
        ):
            raise ValueError("Use an ID from status and a nominal capacity from 1 to 1000 Ah")
        return f"monitor capacity {args.battery} {args.ah:.3f}", "monitor_capacity saved"
    raise ValueError("Unknown settings action")


def exchange(session, command: str, prefix: str) -> str:
    session.send(command)
    line = session.wait_for(lambda text: text.startswith(prefix) or text.startswith("error "), 10)
    if line.startswith("error "):
        raise ValueError("Firmware rejected the settings operation; check the command and firmware version")
    return line


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", default="COM4")
    sub = parser.add_subparsers(dest="action", required=True)
    sub.add_parser("status")
    sub.add_parser("hostname").add_argument("value", help="Lowercase name without .local")
    sub.add_parser("ntp").add_argument("value", help="router (default), IPv4 address or DNS hostname")
    capacity = sub.add_parser("capacity")
    capacity.add_argument("--battery", required=True, help="Stable battery ID printed by status")
    capacity.add_argument("--ah", type=float, required=True)
    args = parser.parse_args(argv)
    try:
        command = operation(args) if args.action != "status" else None  # Validate before opening COM.
        with open_serial(args.port) as port:
            session = SerialSession(port, PrivateTranscript())
            synchronize(session)
            if command:
                result = exchange(session, *command)
                if result != command[1]:
                    raise ValueError("Unexpected settings acknowledgement")
                print("Saved. Changes apply without reboot.")
            else:
                network = exchange(session, "network status", "network_status ")
                batteries = exchange(session, "monitor capacities", "monitor_capacities ")
                print(
                    json.dumps(
                        {
                            "network": json.loads(network.split(" ", 1)[1]),
                            **json.loads(batteries.split(" ", 1)[1]),
                        },
                        indent=2,
                    )
                )
        return 0
    except (OSError, ValueError, RuntimeError, TimeoutError) as error:
        print(f"Settings failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
