import base64
import contextlib
import hashlib
import http.server
import io
import json
from pathlib import Path
import ssl
import struct
import tempfile
import threading
import unittest
from unittest.mock import Mock, patch

from tools import ota


def image(payload_size=256, *, chip=0, project=b'batdog', version=b'0.4.0'):
    payload = bytearray(payload_size)
    payload[:4] = b'\x32\x54\xcd\xab'
    payload[16:48] = version.ljust(32, b'\0')
    payload[48:80] = project.ljust(32, b'\0')
    header = bytearray(24)
    header[0], header[1], header[23] = 0xE9, 1, 1
    struct.pack_into('<H', header, 12, chip)
    data = header + struct.pack('<II', 0x3F400020, len(payload)) + payload
    checksum = 0xEF
    for byte in payload:
        checksum ^= byte
    data += bytes((15 - len(data) % 16) % 16) + bytes([checksum])
    return bytes(data + hashlib.sha256(data).digest())


class OtaToolsTests(unittest.TestCase):
    def test_descriptor_policy_with_valid_checksums(self):
        for version in (b'0.4.0', b'0.6.5', b'1.0.0', b'999.999.999', b'0.4.' + b'0' * 27):
            self.assertEqual(ota.validate_image(image(version=version))['version'], version.decode())
        for fields, reason in (
            ({'chip': 5}, 'target'),
            ({'chip': 256}, 'target'),
            ({'project': b'batdog-test'}, 'project'),
            ({'version': b'0.3.999'}, 'OTA-capable'),
            ({'version': b'1.1000.0'}, 'OTA-capable'),
            ({'version': b'0.4.' + b'0' * 28}, 'OTA-capable'),
        ):
            with self.subTest(fields=fields), self.assertRaisesRegex(ota.OtaError, reason):
                ota.validate_image(image(**fields))

    def test_application_slot_boundary(self):
        # One segment, 32 header bytes, 16 bytes of padding/checksum and 32 digest bytes.
        size = 0x1E0000
        exact = image(size - 80)
        self.assertEqual(len(exact), size)
        ota.validate_image(exact)
        with self.assertRaisesRegex(ota.OtaError, 'fits the OTA slot'):
            ota.validate_image(image(size - 64))

    def test_image_integrity_and_target(self):
        valid = image()
        self.assertEqual(ota.validate_image(valid)['version'], '0.4.0')
        for offset in (0, 1, 12, 23, 32, 50, 80, 303, len(valid) - 1):
            broken = bytearray(valid)
            broken[offset] ^= 1
            with self.subTest(offset=offset), self.assertRaises(ota.OtaError):
                ota.validate_image(broken)
        for data in (valid[:-1], valid + b'x', bytes(ota.MAX_IMAGE + 1), b''):
            with self.assertRaises(ota.OtaError):
                ota.validate_image(data)

    def test_wire_identity_and_no_password_in_trust(self):
        password = 'Synthetic password 123'
        wire, trust = ota.make_identity(password)
        self.assertEqual(len(wire), 1016)
        self.assertEqual(wire[20:52], hashlib.sha256(ota.derive(password, wire[4:20])).digest())
        cert_length, key_length = struct.unpack_from('<HH', wire, 52)
        self.assertEqual(wire[56 : 56 + cert_length], base64.b64decode(trust['certificate_der']))
        self.assertLessEqual(key_length, 192)
        self.assertEqual(trust, ota.validate_trust(trust))
        self.assertNotIn(password.encode(), wire)
        self.assertNotIn(password, json.dumps(trust))
        self.assertNotIn('private', json.dumps(trust))

    def test_hidden_input_required_and_confirmed(self):
        with patch.object(ota.getpass, 'getpass', side_effect=ota.getpass.GetPassWarning), self.assertRaises(
            ota.OtaError
        ):
            ota.password_prompt()
        for responses in (['short'], ['a long password', 'another long password']):
            with patch.object(ota.getpass, 'getpass', side_effect=responses), self.assertRaises(ota.OtaError):
                ota.password_prompt(confirm=True)

    def test_cli_failure_never_echoes_unexpected_secret_error(self):
        output = io.StringIO()
        with patch.object(
            ota, 'password_prompt', side_effect=RuntimeError('secret not for logs')
        ), contextlib.redirect_stderr(output):
            self.assertEqual(ota.main(['setup']), 1)
        self.assertNotIn('secret not for logs', output.getvalue())

    def test_origin_validation(self):
        _, trust = ota.make_identity('Synthetic password 123')
        for url in (
            'http://localhost',
            'https://admin:password@localhost',
            'https://@localhost',
            'https://localhost:0',
            'https://localhost/path',
            'https://localhost?x=1',
        ):
            with self.assertRaises(ota.OtaError):
                ota.Client(url, trust, 'Synthetic password 123')

    def test_cli_rejects_bad_inputs_and_unreachable_device_before_password(self):
        _, trust = ota.make_identity('Synthetic password 123')
        with tempfile.TemporaryDirectory() as tmp, patch.object(
            ota, 'password_prompt'
        ) as prompt, patch.object(ota.http.client, 'HTTPSConnection') as connect, contextlib.redirect_stderr(
            io.StringIO()
        ):
            pin = Path(tmp) / 'trust.json'
            pin.write_text(json.dumps(trust))
            binary = Path(tmp) / 'app.bin'
            binary.write_bytes(b'invalid')
            args = ['--trust', str(pin), '--image', str(binary), '--url']
            self.assertEqual(ota.main(['upload', *args, 'https://localhost']), 1)
            self.assertEqual(ota.main(['status', *args, 'http://localhost']), 1)
            connect.assert_not_called()
            binary.write_bytes(image())
            connect.return_value.connect.side_effect = ConnectionRefusedError()
            for command in ('status', 'upload'):
                connect.reset_mock()
                self.assertEqual(ota.main([command, *args, 'https://localhost']), 1)
                connect.return_value.connect.assert_called_once()
                connect.return_value.close.assert_called_once()
                connect.return_value.putrequest.assert_not_called()
            prompt.assert_not_called()

    def test_cli_closes_probe_and_rechecks_pin_after_prompt(self):
        _, trust = ota.make_identity('Synthetic password 123')
        probe, changed = Mock(), Mock()
        probe.sock.getpeercert.return_value = base64.b64decode(trust['certificate_der'])
        changed.sock.getpeercert.return_value = b'different certificate'

        def enter_password():
            probe.sock.getpeercert.assert_called_once_with(binary_form=True)
            probe.putrequest.assert_not_called()
            probe.close.assert_called_once()
            changed.connect.assert_not_called()
            return 'Synthetic password 123'

        with tempfile.TemporaryDirectory() as tmp, patch.object(
            ota.http.client, 'HTTPSConnection', side_effect=[probe, changed]
        ), patch.object(
            ota, 'password_prompt', side_effect=enter_password
        ) as prompt, contextlib.redirect_stderr(io.StringIO()) as errors:
            pin = Path(tmp) / 'trust.json'
            pin.write_text(json.dumps(trust))
            self.assertEqual(ota.main(['status', '--trust', str(pin), '--url', 'https://localhost']), 1)
            prompt.assert_called_once_with()
            self.assertIn('certificate', errors.getvalue())
            changed.putrequest.assert_not_called()
            changed.close.assert_called_once()

    def test_usb_setup_exact_chunks_trust_and_reboot(self):
        wire, trust = ota.make_identity('Synthetic password 123')

        class Session:
            def __init__(self, *args):
                self.last = ''
                self.received = bytearray()
                self.rebooted = False

            def send(self, command):
                self.last = command
                if command.startswith('ota chunk '):
                    self.received.extend(bytes.fromhex(command.split()[-1]))

            def wait_for(self, predicate, timeout=5):
                if self.last.startswith('ota begin '):
                    reply = 'ota_ready ' + self.last.split()[-1]
                elif self.last.startswith('ota chunk '):
                    reply = 'ota_chunk ' + self.last.split()[2] + ' ' + str(len(self.received))
                elif self.last.startswith('ota commit '):
                    reply = 'ota_result ' + self.last.split()[-1] + ' saved'
                elif self.last == 'ota trust':
                    reply = 'ota_trust ' + json.dumps(trust)
                else:
                    reply = 'ready board=ttgo-t8 firmware=0.4.0 protocol=1'
                assert predicate(reply)
                return reply

            def request(self, command, expected):
                self.last = command
                self.rebooted = command == 'reboot'

        session = Session()
        with tempfile.TemporaryDirectory() as tmp, patch.object(
            ota, 'make_identity', return_value=(wire, trust)
        ), patch.object(ota, 'open_serial', return_value=contextlib.nullcontext(None)), patch.object(
            ota, 'SerialSession', return_value=session
        ), patch.object(ota, 'synchronize'):
            path = Path(tmp) / 'trust.json'
            ota.usb_setup('COM-test', path, 'Synthetic password 123')
            self.assertEqual(bytes(session.received), wire)
            self.assertTrue(session.rebooted)
            self.assertEqual(json.loads(path.read_text()), trust)

    def test_real_tls_pin_authentication_upload_and_boot_confirmation(self):
        from cryptography.hazmat.primitives import serialization

        wire, trust = ota.make_identity('Synthetic password 123')
        cert_length, key_length = struct.unpack_from('<HH', wire, 52)
        cert = wire[56 : 56 + cert_length]
        key = serialization.load_der_private_key(wire[824 : 824 + key_length], None)
        token = 'Bearer ' + ota.derive('Synthetic password 123', bytes.fromhex(trust['salt'])).hex()
        state = {'partition': 'ota_0', 'board': 'ttgo-t8', 'boot_confirmed': True, 'firmware': '0.4.0'}
        observed = []

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def do_GET(self):
                observed.append(('GET', self.headers.get('Authorization')))
                if self.headers.get('Authorization') != token:
                    self.send_response(401)
                    self.end_headers()
                    return
                body = json.dumps(state).encode()
                self.send_response(200)
                self.send_header('Content-Length', str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def do_POST(self):
                observed.append(('POST', self.headers.get('Authorization')))
                data = self.rfile.read(int(self.headers['Content-Length']))
                self.server.test.assertEqual(
                    self.headers['X-Batdog-SHA256'], hashlib.sha256(data).hexdigest()
                )
                self.server.test.assertEqual(self.headers.get('Authorization'), token)
                state.update(partition='ota_1', **ota.validate_image(data))
                body = b'{"accepted":true}'
                self.send_response(202)
                self.send_header('Content-Length', str(len(body)))
                self.end_headers()
                self.wfile.write(body)

        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            (folder / 'cert.pem').write_text(ssl.DER_cert_to_PEM_cert(cert))
            (folder / 'key.pem').write_bytes(
                key.private_bytes(
                    serialization.Encoding.PEM,
                    serialization.PrivateFormat.TraditionalOpenSSL,
                    serialization.NoEncryption(),
                )
            )
            context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            context.load_cert_chain(folder / 'cert.pem', folder / 'key.pem')
            server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
            server.test = self
            server.socket = context.wrap_socket(server.socket, server_side=True)
            thread = threading.Thread(target=server.serve_forever, daemon=True)
            thread.start()
            try:
                url = 'https://127.0.0.1:' + str(server.server_port)
                client = ota.Client(url, trust, 'Synthetic password 123')
                self.assertTrue(client.status()['boot_confirmed'])
                wrong = dict(trust, certificate_der=base64.b64encode(cert + b'x').decode())
                count = len(observed)
                with self.assertRaises(ota.OtaError):
                    ota.Client(url, wrong, 'Synthetic password 123').status()
                self.assertEqual(
                    len(observed), count, 'Certificate mismatch must fail before HTTP credentials'
                )
                with self.assertRaises(ota.OtaError):
                    ota.Client(url, trust, 'Wrong password 123').status()
                # Exercise both CLI paths against real loopback TLS. A probe must
                # neither send an HTTP request nor count as a failed login.
                pin, binary = folder / 'trust.json', folder / 'app.bin'
                binary.write_bytes(image())
                args = ['--url', url, '--trust', str(pin), '--image', str(binary)]
                _, other = ota.make_identity('Another device password')
                pin.write_text(json.dumps(other))
                count = len(observed)
                with patch.object(ota, 'password_prompt') as prompt, contextlib.redirect_stderr(
                    io.StringIO()
                ):
                    for command in ('status', 'upload'):
                        self.assertEqual(ota.main([command, *args]), 1)
                    prompt.assert_not_called()
                self.assertEqual(len(observed), count)
                pin.write_text(json.dumps(trust))
                with patch.object(
                    ota, 'password_prompt', return_value='Synthetic password 123'
                ) as prompt, contextlib.redirect_stdout(io.StringIO()) as stdout, contextlib.redirect_stderr(
                    io.StringIO()
                ) as stderr:
                    self.assertEqual(ota.main(['status', *args]), 0)
                    self.assertTrue(json.loads(stdout.getvalue())['boot_confirmed'])
                    self.assertEqual(ota.main(['upload', *args]), 0)
                    self.assertEqual(prompt.call_count, 2)
                    self.assertNotIn(token, stderr.getvalue() + stdout.getvalue())
                self.assertEqual([method for method, _ in observed[count:]], ['GET', 'GET', 'POST', 'GET'])
                state['partition'] = 'ota_0'
                output = io.StringIO()
                data = image(65536)
                result = ota.upload(client, data, wait=5, progress=ota.UploadProgress(output))
                self.assertEqual(result['partition'], 'ota_1')
                self.assertEqual(result['image_digest'], data[-32:].hex())
                text = output.getvalue()
                self.assertIn('  0%', text)
                self.assertIn('100%', text)
                self.assertIn(f'{len(data):,}/{len(data):,} bytes', text)
                self.assertIn('Waiting for the device to validate', text)
                self.assertIn('Waiting for restart and boot confirmation', text)
                self.assertTrue(text.endswith('New firmware boot confirmed.\n'))
                self.assertNotIn(token, text)
            finally:
                server.shutdown()
                server.server_close()
                thread.join(3)

    def test_upload_requires_confirmed_t8_in_a_known_slot_before_post(self):
        for bad in (
            {'board': 'other'},
            {'partition': None},
            {'partition': 'factory'},
            {'boot_confirmed': 'false'},
            {'boot_confirmed': 1},
            {'reboot_pending': True},
        ):
            client = Mock()
            client.status.return_value = dict(
                {'board': 'ttgo-t8', 'partition': 'ota_1', 'boot_confirmed': True}, **bad
            )
            with self.subTest(bad=bad):
                with self.assertRaises(ota.OtaError):
                    ota.upload(client, image(), wait=0)
                client.request.assert_not_called()

    def test_upload_rejects_malformed_or_mismatched_confirmation(self):
        data = image()
        before = {'board': 'ttgo-t8', 'partition': 'ota_1', 'boot_confirmed': True}
        after = dict(before, partition='ota_0', firmware='0.4.0', image_digest=data[-32:].hex())
        for bad in (
            {'board': 'other'},
            {'partition': 'factory'},
            {'partition': None},
            {'boot_confirmed': 'false'},
            {'boot_confirmed': 1},
            {'firmware': '0.4.1'},
            {'image_digest': '0' * 64},
        ):
            client = Mock()
            status = {**after, **bad}
            if status['partition'] is None:
                del status['partition']
            client.status.side_effect = [before, status]
            client.request.return_value = {'accepted': True}
            with self.subTest(bad=bad), patch.object(
                ota.time, 'monotonic', side_effect=[0, 0, 2]
            ), patch.object(ota.time, 'sleep'), self.assertRaises(ota.OtaError):
                ota.upload(client, data, wait=1)

    def test_upload_waits_for_opposite_slot_and_confirmation(self):
        data = image()
        before = {'board': 'ttgo-t8', 'partition': 'ota_1', 'boot_confirmed': True}
        after = dict(before, partition='ota_0', firmware='0.4.0', image_digest=data[-32:].hex())
        client = Mock()
        client.status.side_effect = [
            before,
            before,
            ConnectionResetError(),
            dict(after, boot_confirmed=False),
            after,
        ]
        client.request.return_value = {'accepted': True}
        with patch.object(ota.time, 'sleep'):
            self.assertEqual(ota.upload(client, data), after)
        client.request.assert_called_once()

    def test_upload_does_not_report_success_on_old_or_unconfirmed_boot(self):
        class Client:
            def status(self):
                return {'board': 'ttgo-t8', 'boot_confirmed': True, 'partition': 'ota_0'}

            def request(self, *args):
                return {'accepted': True}

        with patch.object(ota.time, 'monotonic', side_effect=[0, 0, 2]), patch.object(
            ota.time, 'sleep'
        ), self.assertRaises(ota.OtaError):
            ota.upload(Client(), image(), wait=1)

    def test_interactive_progress_closes_partial_line_on_failure(self):
        output = io.StringIO()
        with patch.object(output, 'isatty', return_value=True):
            progress = ota.UploadProgress(output)
        progress.transfer(0, 100)
        progress.transfer(33, 100)
        progress.finish()
        self.assertIn('\rUploading firmware:  33%', output.getvalue())
        self.assertTrue(output.getvalue().endswith('\n'))
        self.assertNotIn('100%', output.getvalue())
        self.assertNotIn('boot confirmed', output.getvalue())


if __name__ == '__main__':
    unittest.main()
