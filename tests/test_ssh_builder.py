"""SSH builder boundaries and failure handling without a real runtime or network."""

import contextlib
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from unittest.mock import patch

from tools import ssh_builder


ROOT = Path(__file__).resolve().parent.parent


class BuilderTests(unittest.TestCase):
    def setUp(self):
        (ROOT / "build").mkdir(exist_ok=True)
        # Include spaces to exercise Windows native argument quoting.
        self.temp = tempfile.TemporaryDirectory(prefix="ssh builder ", dir=ROOT / "build")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        (self.root / "tools").mkdir()
        for name in ("toolchain.json", "idf-image.lock.json"):
            shutil.copyfile(ROOT / "tools" / name, self.root / "tools" / name)
        shutil.copytree(ROOT / "tools/ssh-builder", self.root / "tools/ssh-builder")
        self.builder = ssh_builder.Builder(self.root)
        self.public_key = "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIFakeTestOnly"
        self.host_key = "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIHostTestOnly"
        self.container_id = "a" * 64
        self.calls = []

    def fake_native(self, arguments, **kwargs):
        self.calls.append(arguments)
        output = ""
        if arguments[:2] == ["ssh-keygen", "-y"]:
            output = self.public_key + "\n"
        elif arguments == ["whoami"]:
            output = "test-machine\\sandbox-user\n"
        elif arguments[:2] == ["ssh-keygen", "-q"]:
            path = Path(arguments[arguments.index("-f") + 1])
            path.write_text("FAKE PRIVATE KEY - NEVER A REAL CREDENTIAL")
        elif arguments[:2] == ["wslc", "run"]:
            Path(arguments[arguments.index("--cidfile") + 1]).write_text(self.container_id)
        elif arguments[:3] == ["wslc", "container", "inspect"]:
            output = json.dumps(
                [
                    {
                        "State": {"Running": True},
                        "Ports": {
                            "2222/tcp": [
                                {"HostIp": "127.0.0.1", "HostPort": "2222"},
                            ]
                        },
                    }
                ]
            )
        elif arguments[:2] == ["wslc", "exec"]:
            output = self.host_key + "\n"
        return subprocess.CompletedProcess(arguments, 0, output, "")

    def configured(self):
        with patch.object(ssh_builder, "native", side_effect=self.fake_native), contextlib.redirect_stdout(
            io.StringIO()
        ):
            self.builder.start()

    def test_start_masks_client_credentials_and_mounts_only_public_key_directory(self):
        self.configured()
        run = next(args for args in self.calls if args[:2] == ["wslc", "run"])
        self.assertIn("127.0.0.1:2222:2222", run)
        self.assertIn("/project/.tools:ro,nosuid,nodev,noexec,size=1m", run)
        self.assertIn(
            f"type=bind,source={self.builder.public.parent},target=/run/batdog-client,readonly", run
        )
        self.assertFalse(any(str(self.builder.private.parent) in value for value in run))
        build = next(args for args in self.calls if args[:2] == ["wslc", "build"])
        self.assertEqual(build[-1], str(self.root / "tools/ssh-builder"))
        self.assertIn("IDF_IMAGE=espressif/idf@sha256:", " ".join(build))
        self.assertEqual(self.builder.known_hosts.read_text(), f"[127.0.0.1]:2222 {self.host_key}\n")

    def test_runtime_denial_does_not_generate_keys_or_state(self):
        with patch.object(ssh_builder, "native", side_effect=RuntimeError("E_ACCESSDENIED")):
            with self.assertRaisesRegex(RuntimeError, "E_ACCESSDENIED"):
                self.builder.start()
        self.assertFalse(self.builder.state.exists())

    def test_unverifiable_or_public_listener_is_rejected_and_container_stopped(self):
        for ip in ("0.0.0.0", "::", None):
            with self.subTest(ip=ip):
                with self.assertRaisesRegex(RuntimeError, "loopback-only"):
                    ssh_builder.require_loopback(
                        {
                            "HostConfig": {
                                "PortBindings": {
                                    "2222/tcp": [{"HostIp": ip, "HostPort": "2222"}],
                                }
                            }
                        },
                        2222,
                    )
        self.configured()
        with patch.object(ssh_builder, "native", side_effect=self.fake_native), patch.object(
            ssh_builder, "require_loopback", side_effect=RuntimeError("bad binding")
        ):
            with self.assertRaisesRegex(RuntimeError, "bad binding"):
                self.builder.start()
        self.assertEqual(self.calls[-1], ["wslc", "stop", self.container_id])

    def test_wslc_top_level_and_docker_port_formats_are_verified(self):
        # Top-level Ports matches the user's actual WSLC 3.0.3 inspection capture.
        binding = {"2222/tcp": [{"HostIp": "127.0.0.1", "HostPort": "2222"}]}
        for info in (
            {"Ports": binding, "NetworkSettings": {"Networks": {"bridge": {}}}, "HostConfig": {}},
            {"NetworkSettings": {"Ports": binding}},
            {"NetworkSettings": None, "HostConfig": {"PortBindings": binding}},
        ):
            with self.subTest(info=info):
                ssh_builder.require_loopback(info, 2222)
        for info in ({}, {"Ports": {}}, {"Ports": binding}):
            with self.assertRaisesRegex(RuntimeError, "loopback-only"):
                ssh_builder.require_loopback(info, 2223)

    def test_conflicting_inspect_formats_do_not_hide_a_wildcard_binding(self):
        with self.assertRaisesRegex(RuntimeError, "loopback-only"):
            ssh_builder.require_loopback(
                {
                    "Ports": {"2222/tcp": [{"HostIp": "127.0.0.1", "HostPort": "2222"}]},
                    "HostConfig": {"PortBindings": {"2222/tcp": [{"HostIp": "0.0.0.0", "HostPort": "2222"}]}},
                },
                2222,
            )

    def test_host_identity_change_is_not_silently_trusted(self):
        self.configured()
        before = self.builder.known_hosts.read_bytes()
        self.host_key = "ssh-ed25519 AAAADifferentHost"
        with patch.object(ssh_builder, "native", side_effect=self.fake_native):
            with self.assertRaisesRegex(RuntimeError, "Pinned host key changed"):
                self.builder.pin_host_key(self.container_id)
        self.assertEqual(self.builder.known_hosts.read_bytes(), before)

    def test_restart_reuses_keys_and_container_and_remove_preserves_keys(self):
        self.configured()
        before = self.builder.private.read_bytes()
        self.calls.clear()
        with patch.object(ssh_builder, "native", side_effect=self.fake_native), contextlib.redirect_stdout(
            io.StringIO()
        ):
            self.builder.start()
            self.builder.manage("remove")
        self.assertFalse(
            any(args[:2] in (["wslc", "build"], ["wslc", "run"], ["ssh-keygen", "-q"]) for args in self.calls)
        )
        self.assertEqual(self.builder.private.read_bytes(), before)
        self.assertTrue(self.builder.known_hosts.exists())
        self.assertFalse(self.builder.manifest.exists())
        self.assertNotIn(["wslc", "volume", "remove"], [args[:3] for args in self.calls])

    def test_ssh_uses_only_dedicated_identity_pinned_host_and_no_personal_config(self):
        self.configured()
        arguments = self.builder.ssh_arguments("probe")
        self.assertEqual(arguments[1:3], ["-F", "none"])
        self.assertIn("StrictHostKeyChecking=yes", arguments)
        self.assertIn("IdentityAgent=none", arguments)
        self.assertIn("BatchMode=yes", arguments)
        self.assertIn(str(self.builder.private), arguments)
        self.assertEqual(arguments[-2:], ["builder@127.0.0.1", "probe"])
        self.assertFalse(any(arg == "wslc" for arg in arguments))
        with self.assertRaises(ValueError):
            self.builder.ssh_arguments("probe; whoami")

    def test_failed_remote_probe_is_not_reported_as_success(self):
        self.configured()
        with patch.object(
            ssh_builder, "native", return_value=subprocess.CompletedProcess([], 0, "unrelated\n", "")
        ), contextlib.redirect_stdout(io.StringIO()):
            with self.assertRaisesRegex(RuntimeError, "marker is missing"):
                self.builder.connect("probe")

    def test_failed_remote_build_keeps_log_and_rejects_stale_artifacts(self):
        self.configured()
        output = self.root / "build/ttgo-t8"
        output.mkdir(parents=True)
        (output / "flasher_args.json").write_text("{}")
        (output / "build-ssh.log").write_text("old build marker")
        process = unittest.mock.Mock(stdout=io.StringIO("compiler diagnostic\n"))
        process.wait.return_value = 7
        with patch.object(ssh_builder.subprocess, "Popen", return_value=process), contextlib.redirect_stdout(
            io.StringIO()
        ) as console:
            with self.assertRaisesRegex(RuntimeError, "Do not flash previous artifacts"):
                self.builder.connect("build")
        self.assertIn("compiler diagnostic", console.getvalue())
        self.assertEqual((output / "build-ssh.log").read_text(), "compiler diagnostic\n")
        (archive,) = output.glob("build-ssh-*.log")
        self.assertEqual(archive.read_text(), "compiler diagnostic\n")
        metadata = json.loads(archive.with_suffix(".json").read_text())
        self.assertEqual(metadata["exit_code"], 7)
        self.assertEqual(metadata["log"], archive.name)
        # A subsequent attempt must preserve this failed run for diagnosis.
        process.stdout = io.StringIO("next compiler diagnostic\n")
        process.wait.return_value = 0
        with patch.object(ssh_builder.subprocess, "Popen", return_value=process), contextlib.redirect_stdout(
            io.StringIO()
        ):
            self.builder.connect("build")
        self.assertEqual(archive.read_text(), "compiler diagnostic\n")
        self.assertEqual(len(list(output.glob("build-ssh-*.log"))), 2)
        self.assertEqual((output / "build-ssh.log").read_text(), "next compiler diagnostic\n")

    def test_changed_port_does_not_reuse_an_existing_container(self):
        self.configured()
        self.calls.clear()
        self.builder.port = 2223
        with patch.object(ssh_builder, "native", side_effect=self.fake_native):
            with self.assertRaisesRegex(RuntimeError, "settings changed"):
                self.builder.start()
        self.assertFalse(any(args[:2] == ["wslc", "run"] for args in self.calls))

    def test_agent_identity_is_separate_and_authorization_does_not_copy_private_keys(self):
        self.configured()
        original = self.builder.private.read_bytes()
        self.calls.clear()
        with patch.object(ssh_builder, "native", side_effect=self.fake_native), contextlib.redirect_stdout(
            io.StringIO()
        ):
            self.builder.prepare_agent()
            self.builder.authorize_agent()
        request = json.loads(self.builder.agent_request.read_text())
        self.assertRegex(request["public_key"], r"^agent_ed25519_[0-9a-f]{12}\.pub$")
        self.assertEqual(self.builder.private.read_bytes(), original)
        self.assertTrue((self.builder.public.parent / request["public_key"]).exists())
        execution = next(args for args in self.calls if args[:2] == ["wslc", "exec"])
        self.assertIn("/run/batdog-client/client_ed25519.pub", execution[-1])
        self.assertIn(request["public_key"], execution[-1])
        self.assertNotIn("/private/", execution[-1])
        self.assertEqual(json.loads(self.builder.agent_authorized.read_text()), request)
        self.assertFalse(any(args[:2] == ["wslc", "run"] for args in self.calls))

    def test_private_identity_selection_keeps_user_and_agent_keys_separate(self):
        self.configured()
        with patch.object(ssh_builder, "native", side_effect=self.fake_native), contextlib.redirect_stdout(
            io.StringIO()
        ):
            self.builder.prepare_agent()
            _, agent_private, _ = self.builder.agent_paths()
        original_open = Path.open

        def private_to_user(path, *args, **kwargs):
            if path == self.builder.private:
                raise PermissionError("private to normal user")
            return original_open(path, *args, **kwargs)

        with patch.object(ssh_builder, "native", side_effect=self.fake_native), patch.object(
            Path, "open", private_to_user
        ):
            self.assertEqual(self.builder.readable_identity(), agent_private)
            self.assertIn(str(agent_private), self.builder.ssh_arguments("probe"))
        self.assertEqual(self.builder.readable_identity(), self.builder.private)

    def test_agent_authorization_rejects_paths_outside_the_public_key_directory(self):
        self.configured()
        ssh_builder.write_text(
            self.builder.agent_request,
            json.dumps(
                {
                    "account": "sandbox",
                    "public_key": "../private/client_ed25519",
                }
            ),
        )
        with patch.object(ssh_builder, "native") as command:
            with self.assertRaisesRegex(RuntimeError, "Invalid agent public-key filename"):
                self.builder.authorize_agent()
        command.assert_not_called()

    @unittest.skipUnless(shutil.which("ssh-keygen"), "Requires OpenSSH key generator")
    def test_real_disposable_key_generation_and_public_key_derivation(self):
        # Generated only in a temporary ignored build directory and removed by cleanup.
        self.builder.ensure_key()
        original = self.builder.private.read_bytes()
        self.assertTrue(self.builder.public.read_text().startswith("ssh-ed25519 "))
        self.builder.ensure_key()
        self.assertEqual(self.builder.private.read_bytes(), original)

    @unittest.skipUnless(shutil.which("ssh"), "Requires OpenSSH client")
    def test_real_openssh_parses_paths_with_spaces_without_network_connection(self):
        self.configured()
        arguments = self.builder.ssh_arguments("probe")
        result = subprocess.run(
            arguments[:1] + ["-G"] + arguments[1:], capture_output=True, text=True, timeout=10
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("hostname 127.0.0.1", result.stdout)
        self.assertIn(str(self.builder.known_hosts).replace("\\", "/"), result.stdout)


@unittest.skipUnless(Path("C:/Program Files/Git/bin/bash.exe").is_file(), "Requires Git Bash")
class DispatchTests(unittest.TestCase):
    def test_shell_text_and_interactive_sessions_are_rejected_before_sdk_initialization(self):
        for command in ("", "bash", "probe; echo injected", "build --help", "probe\nbuild"):
            with self.subTest(command=command):
                result = subprocess.run(
                    ["C:/Program Files/Git/bin/bash.exe", str(ROOT / "tools/ssh-builder/run-command.sh")],
                    env=dict(os.environ, SSH_ORIGINAL_COMMAND=command),
                    capture_output=True,
                    text=True,
                    timeout=10,
                )
                self.assertEqual(result.returncode, 64, result.stdout + result.stderr)
                self.assertIn("Only the exact commands", result.stderr)


if __name__ == "__main__":
    unittest.main()
