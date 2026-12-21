"""Manage the user-started SSH builder; probe/build need only Windows OpenSSH."""

import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import time


ROOT = Path(__file__).resolve().parent.parent


def native(arguments, *, stream=False, check=True):
    result = subprocess.run(
        arguments,
        stdin=subprocess.DEVNULL,
        text=True,
        encoding="utf-8",
        errors="replace",
        stdout=None if stream else subprocess.PIPE,
        stderr=None if stream else subprocess.PIPE,
    )
    if check and result.returncode:
        detail = "" if stream else (result.stderr + result.stdout).strip()
        raise RuntimeError(f"{arguments[0]} {arguments[1]} failed (exit {result.returncode}). {detail}")
    return result


def write_text(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(value, encoding="utf-8", newline="\n")


def ensure_identity(private, public, comment):
    private.parent.mkdir(parents=True, exist_ok=True)
    if not private.exists():
        if Path(str(private) + ".pub").exists() or public.exists():
            raise RuntimeError(
                "Private key is missing but its public key exists. Refusing silent key rotation."
            )
        native(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-C", comment, "-f", str(private)])
    fields = native(["ssh-keygen", "-y", "-f", str(private)]).stdout.split()
    if len(fields) < 2 or fields[0] != "ssh-ed25519" or not re.fullmatch(r"[A-Za-z0-9+/=]+", fields[1]):
        raise RuntimeError("The builder identity must be an Ed25519 key.")
    key = " ".join(fields[:2])
    if public.exists() and public.read_text().strip() != key:
        raise RuntimeError("Public key does not match the existing private key. Refusing silent rotation.")
    write_text(public, key + "\n")


def inspect_container(container_id):
    data = json.loads(native(["wslc", "container", "inspect", container_id]).stdout)
    return data[0] if isinstance(data, list) else data


def require_loopback(info, port):
    # WSLC 3.0.3 reports Ports at the top level; Docker nests these fields.
    # Check every reported representation so conflicting bindings cannot be ignored.
    port_maps = (
        info.get("Ports"),
        (info.get("NetworkSettings") or {}).get("Ports"),
        (info.get("HostConfig") or {}).get("PortBindings"),
    )
    bindings = [binding for mapping in port_maps if mapping for binding in (mapping.get("2222/tcp") or [])]
    if not bindings or any(
        item.get("HostIp", item.get("HostIP")) != "127.0.0.1" or str(item.get("HostPort")) != str(port)
        for item in bindings
    ):
        raise RuntimeError(
            "Cannot verify loopback-only SSH publication from wslc inspect. "
            "The container has been stopped; do not substitute an all-interface mapping."
        )


class Builder:
    def __init__(self, root, port=2222):
        self.root = root.resolve()
        self.port = port
        self.state = self.root / ".tools" / "ssh-builder"
        self.private = self.state / "private" / "client_ed25519"
        self.public = self.state / "public" / "client_ed25519.pub"
        self.known_hosts = self.state / "known_hosts"
        self.manifest = self.state / "container.json"
        self.agent_request = self.state / "agent-key-request.json"
        self.agent_authorized = self.state / "authorized-agent.json"
        self.context = self.root / "tools" / "ssh-builder"
        self.project_id = hashlib.sha256(str(self.root).casefold().encode()).hexdigest()[:12]
        self.name = f"batdog-builder-{self.project_id}"

    def record(self):
        if not self.manifest.is_file():
            raise RuntimeError(
                "No SSH builder configured. Run tools/build-container.ps1 in your normal terminal."
            )
        data = json.loads(self.manifest.read_text(encoding="utf-8"))
        if data["project_root"] != str(self.root) or not re.fullmatch(
            r"[0-9a-f]{12,64}", data["container_id"]
        ):
            raise RuntimeError("Builder state belongs to another checkout or has an invalid container ID.")
        return data

    def configuration(self):
        toolchain = json.loads((self.root / "tools/toolchain.json").read_text())
        lock = json.loads((self.root / "tools/idf-image.lock.json").read_text())
        if lock["idf_version"] != toolchain["idf_version"] or not re.fullmatch(
            r"espressif/idf@sha256:[0-9a-f]{64}", lock["image"]
        ):
            raise RuntimeError("Toolchain and immutable image lock do not match.")
        digest = hashlib.sha256(lock["image"].encode())
        for path in sorted(self.context.iterdir()):
            if path.is_file():
                digest.update(path.name.encode())
                digest.update(path.read_bytes().replace(b"\r\n", b"\n"))
        return {
            "project_root": str(self.root),
            "port": self.port,
            "base_image": lock["image"],
            "idf_version": toolchain["idf_version"],
            "recipe": digest.hexdigest(),
        }

    def ensure_key(self):
        # This entire tree is already Git-ignored. Only public/ is mounted separately.
        ensure_identity(self.private, self.public, f"batdog-builder-{self.project_id}")

    def agent_paths(self):
        # Query the actual token identity; USERNAME can be inherited from the host user.
        account = native(["whoami"]).stdout.strip().casefold()
        if not account:
            raise RuntimeError("Cannot determine the current Windows account.")
        tag = hashlib.sha256(account.encode()).hexdigest()[:12]
        name = f"agent_ed25519_{tag}"
        return account, self.private.parent / name, self.public.parent / (name + ".pub")

    def prepare_agent(self):
        self.record()
        account, private, public = self.agent_paths()
        ensure_identity(private, public, f"batdog-agent-{self.project_id}")
        write_text(
            self.agent_request, json.dumps({"account": account, "public_key": public.name}, indent=2) + "\n"
        )
        print(f"Prepared a separate project identity for {account}.")
        print(f"Public key awaiting authorization: {public}")
        print("In your normal terminal run: ./tools/build-container.ps1 -Action AuthorizeAgent")

    def authorize_agent(self, *, reuse=False):
        source = self.agent_authorized if reuse else self.agent_request
        if not source.is_file():
            raise RuntimeError("No agent public-key request. Have the agent run -Action PrepareAgent first.")
        request = json.loads(source.read_text(encoding="utf-8"))
        name = request["public_key"]
        if not re.fullmatch(r"agent_ed25519_[0-9a-f]{12}\.pub", name):
            raise RuntimeError("Invalid agent public-key filename.")
        public = self.public.parent / name
        if not re.fullmatch(r"ssh-ed25519 [A-Za-z0-9+/=]+", public.read_text().strip()):
            raise RuntimeError("Agent public key is not a plain Ed25519 public key.")
        container_id = self.record()["container_id"]
        # Only a validated basename enters this fixed container-side installation command.
        # The client private keys are never read, copied, or sent by this action.
        command = (
            "set -eu; "
            "ssh-keygen -l -f /run/batdog-client/client_ed25519.pub >/dev/null; "
            f"ssh-keygen -l -f /run/batdog-client/{name} >/dev/null; "
            f"cat /run/batdog-client/client_ed25519.pub /run/batdog-client/{name} "
            "> /etc/ssh/batdog/authorized_keys.tmp; "
            "chmod 644 /etc/ssh/batdog/authorized_keys.tmp; "
            "mv -f /etc/ssh/batdog/authorized_keys.tmp /etc/ssh/batdog/authorized_keys"
        )
        native(["wslc", "exec", container_id, "/bin/sh", "-c", command])
        if not reuse:
            write_text(self.agent_authorized, json.dumps(request, indent=2) + "\n")
        print(f"Authorized project build identity for {request['account']}; existing user key retained.")

    def readable_identity(self):
        try:
            with self.private.open("rb"):
                pass
            return self.private
        except PermissionError:
            _, private, _ = self.agent_paths()
            if not private.is_file():
                raise RuntimeError(
                    "User key is private to another account. Run -Action PrepareAgent in the agent sandbox."
                )
            with private.open("rb"):
                pass
            return private

    def run_arguments(self, image, cidfile):
        for path in (self.root, self.public.parent):
            if "," in str(path):
                raise RuntimeError("wslc mount syntax cannot represent commas in these paths.")
        return [
            "wslc",
            "run",
            "--detach",
            "--name",
            self.name,
            "--cidfile",
            str(cidfile),
            "--publish",
            f"127.0.0.1:{self.port}:2222",
            "--mount",
            f"type=bind,source={self.root},target=/project",
            "--tmpfs",
            "/project/.tools:ro,nosuid,nodev,noexec,size=1m",
            "--mount",
            f"type=bind,source={self.public.parent},target=/run/batdog-client,readonly",
            "--mount",
            f"type=volume,source={self.name}-hostkeys,target=/var/lib/batdog-ssh",
            "--workdir",
            "/project",
            image,
        ]

    def pin_host_key(self, container_id):
        result = None
        for _ in range(25):
            result = native(
                ["wslc", "exec", container_id, "cat", "/var/lib/batdog-ssh/ssh_host_ed25519_key.pub"],
                check=False,
            )
            if result.returncode == 0:
                break
            time.sleep(0.2)
        if result.returncode:
            raise RuntimeError(f"Host key not ready. Inspect with: wslc logs {container_id}")
        fields = result.stdout.split()
        if len(fields) < 2 or fields[0] != "ssh-ed25519" or not re.fullmatch(r"[A-Za-z0-9+/=]+", fields[1]):
            raise RuntimeError("Container returned an invalid SSH host public key.")
        entry = f"[127.0.0.1]:{self.port} {fields[0]} {fields[1]}\n"
        if self.known_hosts.exists() and self.known_hosts.read_text() != entry:
            raise RuntimeError("Pinned host key changed. Investigate; known_hosts was not overwritten.")
        write_text(self.known_hosts, entry)

    def start(self):
        # Fail before generating any credentials if this execution context cannot use wslc.
        native(["wslc", "system", "info"])
        config = self.configuration()
        self.ensure_key()
        if self.manifest.exists():
            saved = self.record()
            if any(saved.get(key) != value for key, value in config.items()):
                raise RuntimeError(
                    "Builder settings changed. Use -Action Remove, then Start to recreate; keys persist."
                )
            container_id = saved["container_id"]
            info = inspect_container(container_id)
            if not info.get("State", {}).get("Running", False):
                native(["wslc", "start", container_id], stream=True)
        else:
            image = f"batdog-ssh-builder:{config['recipe'][:16]}"
            native(
                [
                    "wslc",
                    "build",
                    "--build-arg",
                    f"IDF_IMAGE={config['base_image']}",
                    "--tag",
                    image,
                    str(self.context),
                ],
                stream=True,
            )
            native(["wslc", "volume", "create", f"{self.name}-hostkeys"])
            cidfile = self.state / "container.cid"
            # Only this regular bookkeeping file is replaced; keys/volumes are never removed.
            if cidfile.exists():
                cidfile.unlink()
            native(self.run_arguments(image, cidfile), stream=True)
            container_id = cidfile.read_text().strip()
            if not re.fullmatch(r"[0-9a-f]{12,64}", container_id):
                raise RuntimeError(f"Unexpected container ID; inspect the container named {self.name}.")
            write_text(self.manifest, json.dumps(dict(config, container_id=container_id), indent=2) + "\n")
        try:
            info = inspect_container(container_id)
            write_text(self.state / "inspect.json", json.dumps(info, indent=2) + "\n")
            require_loopback(info, self.port)
            self.pin_host_key(container_id)
            if self.agent_authorized.exists():
                self.authorize_agent(reuse=True)
        except Exception:
            native(["wslc", "stop", container_id], check=False)
            raise
        print(f"SSH builder: {self.name} on 127.0.0.1:{self.port}")
        print(f"Private key (never printed): {self.private}")
        print(f"Pinned server identity: {self.known_hosts}")
        print("Next: ./tools/build-container.ps1 -Action Probe")
        print("Start/stop require your normal terminal. Probe/Build use SSH only.")

    def ssh_arguments(self, action):
        if action not in ("probe", "build"):
            raise ValueError("SSH accepts only probe or build.")
        saved = self.record()
        if not self.private.is_file() or not self.known_hosts.is_file():
            raise RuntimeError(
                "SSH identity or pinned host key is missing; run Start in your normal terminal."
            )
        identity = self.readable_identity()
        return [
            "ssh",
            "-F",
            "none",
            "-T",
            "-i",
            str(identity),
            "-p",
            str(saved["port"]),
            "-o",
            "BatchMode=yes",
            "-o",
            "IdentitiesOnly=yes",
            "-o",
            "IdentityAgent=none",
            "-o",
            "StrictHostKeyChecking=yes",
            "-o",
            f'UserKnownHostsFile="{self.known_hosts.as_posix()}"',
            "-o",
            "GlobalKnownHostsFile=none",
            "-o",
            "ClearAllForwardings=yes",
            "-o",
            "ForwardAgent=no",
            "-o",
            "ConnectTimeout=5",
            "builder@127.0.0.1",
            action,
        ]

    def connect(self, action):
        arguments = self.ssh_arguments(action)
        if action == "probe":
            result = native(arguments)
            print(result.stdout, end="")
            if "BATDOG_BUILDER_OK" not in result.stdout.splitlines():
                raise RuntimeError("SSH succeeded but the expected builder probe marker is missing.")
            print("Authenticated SSH probe passed; no firmware build or flash was started.")
            return
        board = json.loads((self.root / "tools/toolchain.json").read_text())["board"]
        log = self.root / "build" / board / "build-ssh.log"
        log.parent.mkdir(parents=True, exist_ok=True)
        started = datetime.now(timezone.utc)
        archive = log.with_name(f"build-ssh-{started.strftime('%Y%m%dT%H%M%S%fZ')}.log")
        print(f"Saving SSH build output to {log}", flush=True)
        code = None
        with log.open("w", encoding="utf-8", buffering=1) as transcript, archive.open(
            "x", encoding="utf-8", buffering=1
        ) as history:
            try:
                process = subprocess.Popen(
                    arguments,
                    stdin=subprocess.DEVNULL,
                    stdout=subprocess.PIPE,
                    stderr=subprocess.STDOUT,
                    text=True,
                    encoding="utf-8",
                    errors="replace",
                )
                for line in process.stdout:
                    print(line, end="", flush=True)
                    transcript.write(line)
                    history.write(line)
                process.stdout.close()
                code = process.wait()
            finally:
                write_text(
                    archive.with_suffix(".json"),
                    json.dumps(
                        {
                            "started_utc": started.isoformat(),
                            "finished_utc": datetime.now(timezone.utc).isoformat(),
                            "transport": "ssh-builder",
                            "exit_code": code,
                            "log": archive.name,
                        },
                        indent=2,
                    )
                    + "\n",
                )
                print(f"Archived SSH build log: {archive}", flush=True)
        if code:
            raise RuntimeError(f"SSH build failed (exit {code}). Do not flash previous artifacts. See {log}")
        if not (log.parent / "flasher_args.json").is_file():
            raise RuntimeError("SSH returned success but Windows cannot see flasher_args.json.")
        print("SSH build complete. Inspect image identity before flashing; no flash was started.")

    def manage(self, action):
        saved = self.record()
        container_id = saved["container_id"]
        if action == "status":
            native(["wslc", "container", "inspect", container_id], stream=True)
        elif action == "stop":
            native(["wslc", "stop", container_id], stream=True)
        elif action == "remove":
            info = inspect_container(container_id)
            if info.get("State", {}).get("Running", False):
                native(["wslc", "stop", container_id], stream=True)
            native(["wslc", "remove", container_id], stream=True)
            self.manifest.unlink()
            print(
                "Removed this project's container. Client key, host-key volume, and build files are preserved."
            )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "action",
        choices=("start", "stop", "status", "remove", "probe", "build", "prepareagent", "authorizeagent"),
    )
    parser.add_argument("--port", type=int, default=2222)
    args = parser.parse_args()
    if not 1024 <= args.port <= 65535:
        parser.error("port must be between 1024 and 65535")
    builder = Builder(ROOT, args.port)
    try:
        if args.action == "start":
            builder.start()
        elif args.action in ("probe", "build"):
            builder.connect(args.action)
        elif args.action == "prepareagent":
            builder.prepare_agent()
        elif args.action == "authorizeagent":
            builder.authorize_agent()
        else:
            builder.manage(args.action)
    except (OSError, ValueError, KeyError, RuntimeError) as error:
        print(f"SSH builder: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
