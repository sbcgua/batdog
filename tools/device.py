"""Native Windows flash/serial tools. Run using .tools/venv/Scripts/python.exe."""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import re
import secrets
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parent.parent
BOARD = "ttgo-t8"
DEFAULT_BUILD = ROOT / "build" / BOARD
STATUS = re.compile(rf"status board={re.escape(BOARD)} uptime_ms=(\d+) heap_free=(\d+) heap_min=(\d+)")
MAX_LINE_BYTES = 4096


def flash_arguments(build_dir: Path, port: str, baud: int) -> list[str]:
    """Translate generated flash metadata into host paths, without shell quoting."""
    build_dir = build_dir.resolve()
    metadata = json.loads((build_dir / "flasher_args.json").read_text())
    chip = metadata.get("extra_esptool_args", {}).get("chip")
    if chip != "esp32":
        raise ValueError(f"Expected an ESP32 build, found {chip!r}")
    settings = metadata["flash_settings"]
    if settings["flash_size"].upper() != "4MB":
        raise ValueError("Expected the 4 MB TTGO T8 build")
    arguments = [
        "--chip",
        chip,
        "--port",
        port,
        "--baud",
        str(baud),
        "--before",
        "default-reset",
        "--after",
        "hard-reset",
        "write-flash",
        "--flash-mode",
        settings["flash_mode"],
        "--flash-freq",
        settings["flash_freq"],
        "--flash-size",
        settings["flash_size"],
    ]
    files = metadata["flash_files"]
    if not files:
        raise ValueError("Generated metadata contains no images to flash")
    previous_end = 0
    for offset, filename in sorted(files.items(), key=lambda item: int(item[0], 0)):
        image = (build_dir / filename).resolve()
        if not image.is_relative_to(build_dir):
            raise ValueError(f"Flash image lies outside the build directory: {filename}")
        if not image.is_file():
            raise FileNotFoundError(image)
        address = int(offset, 0)
        end = address + image.stat().st_size
        if address < previous_end or end > 4 * 1024 * 1024:
            raise ValueError(f"Overlapping or out-of-range flash image at {offset}")
        previous_end = end
        arguments.extend([offset, str(image)])
    return arguments


class Transcript:
    def __init__(self, path: Path):
        path.parent.mkdir(parents=True, exist_ok=True)
        self.file = path.open("w", encoding="utf-8", buffering=1)
        self.record("HOST", f"Started {datetime.now(timezone.utc).isoformat()}")

    def record(self, direction: str, line: str):
        text = f"{datetime.now(timezone.utc).isoformat()} {direction} {line}"
        print(text, flush=True)
        self.file.write(text + "\n")

    def close(self):
        self.file.close()


class SerialSession:
    """Keep a bounded buffer so partial USB/UART reads do not lose protocol lines."""

    def __init__(self, connection, transcript: Transcript):
        self.connection = connection
        self.transcript = transcript
        self.buffer = bytearray()

    def line_until(self, deadline: float) -> str:
        while True:
            newline = self.buffer.find(b"\n")
            if newline >= 0:
                if newline > MAX_LINE_BYTES:
                    raise ValueError("Device emitted an oversized serial line")
                data = bytes(self.buffer[:newline])
                del self.buffer[: newline + 1]
                line = data.rstrip(b"\r").decode("utf-8", errors="replace")
                self.transcript.record("RX", line)
                return line
            if len(self.buffer) > MAX_LINE_BYTES:
                raise ValueError("Device emitted an oversized serial line")
            if time.monotonic() >= deadline:
                raise TimeoutError("Timed out waiting for a serial response")
            self.buffer.extend(self.connection.read(min(self.connection.in_waiting, 512) or 1))

    def wait_for(self, predicate, timeout: float = 3.0) -> str:
        deadline = time.monotonic() + timeout
        while True:
            line = self.line_until(deadline)
            if predicate(line):
                return line

    def send(self, text: str):
        self.transcript.record("TX", text)
        self.connection.write((text + "\n").encode("ascii"))
        self.connection.flush()

    def request(self, text: str, expected: str, timeout: float = 3.0):
        self.send(text)
        return self.wait_for(lambda line: line == expected, timeout)


def open_serial(port: str):
    # Import lazily: host-independent helpers/tests do not require pyserial installed.
    import serial

    connection = serial.Serial(port=None, baudrate=115200, timeout=0.1, write_timeout=2)
    connection.dtr = False
    connection.rts = False
    connection.port = port
    connection.open()
    return connection


def synchronize(session: SerialSession):
    # The USB bridge may briefly reset the board while opening. Each attempt uses
    # a new token, so boot noise and an earlier reply cannot count as success.
    for attempt in range(3):
        token = "sync-" + secrets.token_hex(6)
        try:
            session.request(f"ping {token}", f"pong {token}")
            return
        except TimeoutError:
            if attempt == 2:
                raise


def ping_batch(session: SerialSession, count: int, label: str):
    for index in range(count):
        token = f"{label}-{index}-{secrets.token_hex(6)}"
        session.request(f"ping {token}", f"pong {token}")


def smoke(port: str, count: int, transcript: Transcript):
    with open_serial(port) as connection:
        session = SerialSession(connection, transcript)
        synchronize(session)
        session.request("ping", "pong")
        session.send("status")
        status = session.wait_for(lambda line: line.startswith("status "))
        if not STATUS.fullmatch(status):
            raise ValueError(f"Unexpected T8 status: {status!r}")
        ping_batch(session, count, "before")
        session.request("invalid-command", "error unknown_command")
        session.request("ping invalid token", "error invalid_ping_token")
        session.request("x" * 160, "error line_too_long")
        # A rejected/oversized request must not leave the parser wedged.
        session.request("ping recovered", "pong recovered")
        session.request("reboot", "rebooting")
        ready = session.wait_for(lambda line: line.startswith("ready "), timeout=10)
        if not re.fullmatch(rf"ready board={re.escape(BOARD)} firmware=\S+ protocol=1", ready):
            raise ValueError(f"Unexpected boot banner: {ready!r}")
        ping_batch(session, count, "after")

    # Release the port and open it again, as a separate monitor/debugger would.
    with open_serial(port) as connection:
        session = SerialSession(connection, transcript)
        synchronize(session)
        session.request("ping reopened", "pong reopened")
    transcript.record(
        "PASS", f"{count * 2} tokenized pings, parser recovery, software reboot, and port reopen"
    )


def monitor(port: str, transcript: Transcript):
    with open_serial(port) as connection:
        session = SerialSession(connection, transcript)
        synchronize(session)
        # Reboot to capture hardware/firmware diagnostics even if initial boot was missed.
        session.request("reboot", "rebooting")
        transcript.record("HOST", "Watching 115200 baud output; Ctrl+C to close the port")
        while True:
            try:
                session.line_until(time.monotonic() + 1)
            except TimeoutError:
                pass


def ble_operation(session: SerialSession, command: str, timeout: float) -> dict:
    """Capture one asynchronous BLE operation, including a concurrent UART ping."""
    operation = "scan" if command == "ble scan" else "read"
    index = 0 if operation == "scan" else int(command.split()[-1])
    token = "ble-live-" + secrets.token_hex(6)
    session.send(command)
    session.send(f"ping {token}")
    capture = {"command": command, "devices": [], "notifications": [], "frames": [], "samples": []}
    deadline = time.monotonic() + timeout
    accepted = pong_seen = False
    result = None
    prefixes = {
        "ble_device ": "devices",
        "ble_rx ": "notifications",
        "ble_frame ": "frames",
        "battery_sample ": "samples",
    }
    # The worker can finish before the console prints the admission reply.
    while not accepted or result is None or not pong_seen:
        line = session.line_until(deadline)
        if line == f"pong {token}":
            pong_seen = True
        elif line == "ble accepted":
            if accepted:
                raise ValueError("Duplicate BLE acceptance")
            accepted = True
        elif line.startswith("error "):
            raise RuntimeError(f"Firmware rejected BLE command: {line}")
        elif line.startswith("ble_result "):
            candidate = json.loads(line[len("ble_result ") :])
            if (
                result is not None
                or not isinstance(candidate, dict)
                or candidate.get("operation") != operation
                or type(candidate.get("index")) is not int
                or candidate["index"] != index
            ):
                raise ValueError(f"Unexpected BLE completion: {candidate!r}")
            status = candidate.get("status")
            error = candidate.get("error")
            success = status == "ok" and "error" not in candidate
            failure = status == "error" and isinstance(error, str) and bool(error)
            if not (success or failure):
                raise ValueError(f"Invalid BLE status: {candidate!r}")
            result = candidate
        else:
            for prefix, collection in prefixes.items():
                if line.startswith(prefix):
                    if result is not None or (collection == "devices") != (operation == "scan"):
                        raise ValueError(f"Unexpected {prefix.strip()} during BLE {operation}")
                    record = json.loads(line[len(prefix) :])
                    if not isinstance(record, dict):
                        raise ValueError(f"Invalid {prefix.strip()} record")
                    capture[collection].append(record)
                    break
    capture["result"] = result
    capture["serial_responsive"] = pong_seen
    return capture


def ble_capture(args, transcript: Transcript, path: Path) -> bool:
    captures = []
    path.parent.mkdir(parents=True, exist_ok=True)
    with open_serial(args.port) as connection:
        session = SerialSession(connection, transcript)
        synchronize(session)
        # A previous client may have timed out on the same index. The worker
        # flushes its result before clearing busy, so an idle report separates
        # any earlier output from our first command.
        session.send("ble status")
        status = session.wait_for(lambda line: line.startswith(("ble_status ", "error ")))
        if status.startswith("error "):
            raise RuntimeError(f"Firmware rejected BLE status: {status}")
        if "busy=1" in status.split():
            raise RuntimeError("BLE worker is busy: error ble_busy")
        if "busy=0" not in status.split():
            raise ValueError(f"Unexpected BLE status: {status!r}")
        command = "ble scan" if args.command == "ble-scan" else f"ble read {args.index}"
        for _ in range(args.repeat if args.command == "ble-read" else 1):
            capture = ble_operation(session, command, 15 if args.command == "ble-scan" else 65)
            captures.append(capture)
            # Preserve completed attempts even if the next one fails or is interrupted.
            path.write_text(json.dumps({"port": args.port, "attempts": captures}, indent=2) + "\n")
            if capture["result"].get("error") == "disconnect_cleanup_failed_reboot_required":
                break
    passed = all(item["result"].get("status") == "ok" for item in captures)
    transcript.record("PASS" if passed else "FAIL", f"BLE capture saved: {path}")
    return passed


def run_esptool(arguments: list[str]):
    return subprocess.run([sys.executable, "-m", "esptool", *arguments], check=True)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "command", choices=["ports", "info", "flash", "smoke", "monitor", "ble-scan", "ble-read"]
    )
    parser.add_argument("--port", default="COM4")
    parser.add_argument("--build-dir", type=Path, default=DEFAULT_BUILD)
    parser.add_argument("--flash-baud", type=int, default=460800)
    parser.add_argument("--count", type=int, default=10, help="Pings before and after software reboot")
    parser.add_argument("--log", type=Path)
    parser.add_argument("--index", type=int, help="One-based index from the latest successful serial scan")
    parser.add_argument("--repeat", type=int, default=1, help="BLE reads of the selected battery (1..10)")
    parser.add_argument("--capture", type=Path, help="Structured BLE capture JSON output")
    args = parser.parse_args(argv)
    if not 1 <= args.count <= 1000 or args.flash_baud <= 0:
        parser.error("count must be 1..1000 and flash-baud must be positive")
    if not 1 <= args.repeat <= 10:
        parser.error("repeat must be 1..10")
    if args.command == "ble-read" and (args.index is None or not 1 <= args.index <= 32):
        parser.error("ble-read requires --index in 1..32, from the latest scan")
    transcript = None
    try:
        if args.command == "ports":
            from serial.tools.list_ports import comports

            for device in comports():
                print(f"{device.device}: {device.description} [{device.hwid}]")
        elif args.command == "info":
            run_esptool(["--port", args.port, "--baud", "115200", "flash-id"])
        elif args.command == "flash":
            run_esptool(flash_arguments(args.build_dir, args.port, args.flash_baud))
        else:
            timestamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S.%fZ")
            log_path = args.log or (args.build_dir / f"serial-{args.command}-{timestamp}.log")
            transcript = Transcript(log_path)
            transcript.record("HOST", f"command={args.command} port={args.port} baud=115200 log={log_path}")
            if args.command == "smoke":
                smoke(args.port, args.count, transcript)
            elif args.command.startswith("ble-"):
                capture_path = args.capture or (args.build_dir / f"{args.command}-{timestamp}.json")
                if not ble_capture(args, transcript, capture_path):
                    return 1
            else:
                monitor(args.port, transcript)
        return 0
    except KeyboardInterrupt:
        return 130
    except Exception as error:
        message = f"{type(error).__name__}: {error}"
        if transcript:
            transcript.record("FAIL", message)
        else:
            print(message, file=sys.stderr)
        return 1
    finally:
        if transcript:
            transcript.close()


if __name__ == "__main__":
    raise SystemExit(main())
