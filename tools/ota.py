"""Private USB OTA setup and certificate-pinned HTTPS application uploads."""

from __future__ import annotations

import argparse
import base64
from contextlib import contextmanager
from datetime import datetime, timedelta, timezone
import getpass
import hashlib
import hmac
import http.client
import json
from pathlib import Path
import secrets
import ssl
import struct
import sys
import time
import urllib.parse
import warnings

try:
    from .device import BOARD, DEFAULT_BUILD, ROOT, open_serial, SerialSession, synchronize
    from .wifi import PrivateTranscript
except ImportError:
    from device import BOARD, DEFAULT_BUILD, ROOT, open_serial, SerialSession, synchronize
    from wifi import PrivateTranscript

DEFAULT_TRUST = ROOT / '.tools/ota/device.json'
MAX_IMAGE = 0x1E0000
ITERATIONS = 100000


class OtaError(ValueError):
    """Only fixed, credential-free messages may be shown to the user."""


class UploadProgress:
    """Keep progress on stderr so stdout remains the final deployment result."""

    def __init__(self, stream=None):
        self.stream = stream if stream is not None else sys.stderr
        self.interactive = self.stream.isatty()
        self.last_percent = -1
        self.last_wait = 0
        self.active_line = False

    def finish(self):
        if self.active_line:
            print(file=self.stream, flush=True)
            self.active_line = False

    def message(self, text):
        self.finish()
        print(text, file=self.stream, flush=True)

    def transfer(self, sent, total):
        percent = sent * 100 // total
        step = 1 if self.interactive else 10
        if percent // step == self.last_percent // step:
            return
        self.last_percent = percent
        text = f'Uploading firmware: {percent:3d}% ({sent:,}/{total:,} bytes)'
        if self.interactive:
            print('\r' + text, end='', file=self.stream, flush=True)
            self.active_line = True
            if sent == total:
                self.finish()
        else:
            print(text, file=self.stream, flush=True)

    def waiting(self, elapsed, limit):
        if int(elapsed) // 5 > self.last_wait:
            self.last_wait = int(elapsed) // 5
            self.message(f'Waiting for restart and boot confirmation: {int(elapsed)}/{limit:g} s...')


def password_prompt(confirm=False):
    with warnings.catch_warnings():
        warnings.simplefilter('error', getpass.GetPassWarning)
        try:
            value = getpass.getpass('OTA administrator password (hidden): ')
            if not 12 <= len(value.encode('utf-8')) <= 128:
                raise OtaError('Use an administrator password of 12–128 UTF-8 bytes.')
            if confirm and value != getpass.getpass('Repeat password (hidden): '):
                raise OtaError('Passwords did not match.')
        except getpass.GetPassWarning:
            raise OtaError('Hidden input unavailable; run in an interactive terminal.') from None
    return value


def derive(password, salt):
    return hashlib.pbkdf2_hmac('sha256', password.encode('utf-8'), salt, ITERATIONS)


def make_identity(password):
    # cryptography is already in the pinned esptool host environment. Imported
    # only for USB setup; upload/status require Python's standard library only.
    from cryptography import x509
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import ec
    from cryptography.x509.oid import NameOID, ExtendedKeyUsageOID

    key = ec.generate_private_key(ec.SECP256R1())
    name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, 'Batdog T8 OTA')])
    now = datetime.now(timezone.utc)
    cert = (
        x509.CertificateBuilder()
        .subject_name(name)
        .issuer_name(name)
        .public_key(key.public_key())
        .serial_number(x509.random_serial_number())
        .not_valid_before(now - timedelta(days=1))
        .not_valid_after(now + timedelta(days=3650))
        .add_extension(x509.BasicConstraints(ca=False, path_length=None), critical=True)
        .add_extension(x509.ExtendedKeyUsage([ExtendedKeyUsageOID.SERVER_AUTH]), critical=False)
        .sign(key, hashes.SHA256())
        .public_bytes(serialization.Encoding.DER)
    )
    private = key.private_bytes(
        serialization.Encoding.DER,
        serialization.PrivateFormat.TraditionalOpenSSL,
        serialization.NoEncryption(),
    )
    salt = secrets.token_bytes(16)
    if len(cert) > 768 or len(private) > 192:
        raise OtaError('Generated certificate/key exceeds the device limit.')
    wire = (
        struct.pack('<I', 1)
        + salt
        + hashlib.sha256(derive(password, salt)).digest()
        + struct.pack('<HH', len(cert), len(private))
        + cert.ljust(768, b'\0')
        + private.ljust(192, b'\0')
    )
    trust = {
        'certificate_der': base64.b64encode(cert).decode('ascii'),
        'salt': salt.hex(),
        'iterations': ITERATIONS,
    }
    return wire, trust


def serial_response(session, prefix, timeout=5):
    value = session.wait_for(lambda line: line.startswith(prefix) or line.startswith('error '), timeout)
    if not value.startswith(prefix):
        raise OtaError('Device rejected OTA setup; check USB status and retry.')
    return value[len(prefix) :]


def export_trust(session):
    session.send('ota trust')
    raw = serial_response(session, 'ota_trust ')
    try:
        return validate_trust(json.loads(raw))
    except (ValueError, TypeError, KeyError):
        raise OtaError('Device returned invalid certificate trust data.') from None


def validate_trust(trust):
    cert = base64.b64decode(trust['certificate_der'], validate=True)
    salt = bytes.fromhex(trust['salt'])
    if not 128 <= len(cert) <= 768 or len(salt) != 16 or trust['iterations'] != ITERATIONS:
        raise OtaError('Invalid device trust file.')
    # Parse DER before storing or using it. No private key is in this file.
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    context.load_verify_locations(cadata=ssl.DER_cert_to_PEM_cert(cert))
    return {
        'certificate_der': base64.b64encode(cert).decode('ascii'),
        'salt': salt.hex(),
        'iterations': ITERATIONS,
    }


def save_trust(path, trust):
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(path.suffix + '.tmp')
    temporary.write_text(json.dumps(trust, indent=2) + '\n', encoding='utf-8')
    temporary.replace(path)


def usb_setup(port, trust_path, password):
    wire, expected = make_identity(password)
    token = secrets.token_hex(6)
    with open_serial(port) as connection:
        session = SerialSession(connection, PrivateTranscript())
        synchronize(session)
        try:
            session.send('ota begin ' + token)
            serial_response(session, 'ota_ready ' + token)
            for start in range(0, len(wire), 40):
                chunk = wire[start : start + 40]
                session.send('ota chunk ' + token + ' ' + chunk.hex())
                serial_response(session, f'ota_chunk {token} {start + len(chunk)}')
            session.send('ota commit ' + token)
            outcome = serial_response(session, f'ota_result {token} ', timeout=15)
            if outcome != 'saved':
                raise OtaError('OTA identity was not saved; existing setup remains unchanged.')
            trust = export_trust(session)
            if trust != expected:
                raise OtaError('USB certificate verification failed; retry setup.')
            save_trust(trust_path, trust)
            session.request('reboot', 'rebooting')
            session.wait_for(lambda line: line.startswith('ready '), timeout=15)
        finally:
            # No transcript, private key file, password file or secret argv.
            del wire
    return trust


def validate_image(data):
    if not 320 <= len(data) <= MAX_IMAGE or data[0] != 0xE9 or not 1 <= data[1] <= 16 or data[23] != 1:
        raise OtaError('Use an ESP32 application image that fits the OTA slot.')
    if struct.unpack_from('<H', data, 12)[0] != 0 or data[32:36] != b'\x32\x54\xcd\xab':
        raise OtaError('Image target or application descriptor is invalid.')
    if data[80:112].split(b'\0', 1)[0] != b'batdog':
        raise OtaError('Image belongs to a different project.')
    try:
        version = data[48 : data.index(b'\0', 48, 80)].decode('ascii')
        fields = version.split('.')
        if (
            len(fields) != 3
            or any(not f.isdecimal() for f in fields)
            or any(int(f) > 999 for f in fields)
            or tuple(map(int, fields)) < (0, 4, 0)
        ):
            raise ValueError
    except (ValueError, UnicodeError):
        raise OtaError('Image must be an OTA-capable Batdog release (0.4.0 or newer).') from None
    offset, checksum = 24, 0xEF
    for _ in range(data[1]):
        if offset + 8 > len(data) - 32:
            raise OtaError('Truncated image segment.')
        length = struct.unpack_from('<I', data, offset + 4)[0]
        offset += 8
        if offset + length > len(data) - 32:
            raise OtaError('Truncated image segment.')
        for value in data[offset : offset + length]:
            checksum ^= value
        offset += length
    checksum_offset = ((offset + 16) // 16) * 16 - 1
    if checksum_offset + 33 != len(data) or data[checksum_offset] != checksum:
        raise OtaError('Image checksum or length is invalid.')
    if not hmac.compare_digest(hashlib.sha256(data[:-32]).digest(), data[-32:]):
        raise OtaError('Image SHA-256 validation failed.')
    return {'version': version, 'image_digest': data[-32:].hex(), 'sha256': hashlib.sha256(data).hexdigest()}


class Client:
    def __init__(self, url, trust, password=None, timeout=8):
        origin = urllib.parse.urlsplit(url)
        if (
            origin.scheme != 'https'
            or not origin.hostname
            or origin.username is not None
            or origin.port == 0
            or origin.path not in ('', '/')
            or origin.query
            or origin.fragment
        ):
            raise OtaError('Use a plain HTTPS origin without credentials or a path.')
        self.host, self.port = origin.hostname, origin.port or 443
        self.cert = base64.b64decode(trust['certificate_der'], validate=True)
        self.timeout = timeout
        if password is None:
            print('Checking the device certificate...', file=sys.stderr, flush=True)
            try:
                # Release the T8's only TLS slot before waiting for input.
                with self._pinned_connection():
                    pass
            except (OSError, http.client.HTTPException) as error:
                raise OtaError(
                    f'Cannot reach the OTA service ({type(error).__name__}). Check the address and HTTPS availability.'
                ) from None
            print('Device certificate verified.', file=sys.stderr, flush=True)
            password = password_prompt()
        self.authorization = 'Bearer ' + derive(password, bytes.fromhex(trust['salt'])).hex()

    @contextmanager
    def _pinned_connection(self):
        # Exact DER pinning replaces CA/hostname trust: connect and compare the
        # USB-enrolled certificate BEFORE sending any HTTP header or credential.
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        context.check_hostname = False
        context.verify_mode = ssl.CERT_NONE
        context.minimum_version = ssl.TLSVersion.TLSv1_2
        connection = http.client.HTTPSConnection(self.host, self.port, context=context, timeout=self.timeout)
        try:
            connection.connect()
            if not hmac.compare_digest(connection.sock.getpeercert(binary_form=True), self.cert):
                raise OtaError(
                    'Device certificate differs from the USB pin. Check the address and selected trust file.'
                )
            yield connection
        finally:
            connection.close()

    def request(self, method, path, data=None, extra=None, progress=None):
        with self._pinned_connection() as connection:
            connection.putrequest(method, path)
            connection.putheader('Authorization', self.authorization)
            connection.putheader('Connection', 'close')
            if data is not None:
                connection.putheader('Content-Type', 'application/octet-stream')
                connection.putheader('Content-Length', str(len(data)))
            for key, value in (extra or {}).items():
                connection.putheader(key, value)
            connection.endheaders()
            if data is not None:
                if progress:
                    progress.transfer(0, len(data))
                for offset in range(0, len(data), 4096):
                    chunk = data[offset : offset + 4096]
                    connection.send(chunk)
                    if progress:
                        progress.transfer(offset + len(chunk), len(data))
                if progress:
                    progress.message('Transfer sent. Waiting for the device to validate the image...')
            response = connection.getresponse()
            if response.status not in (200, 202):
                # Never reflect a response body that could echo Authorization.
                raise OtaError(
                    f'Device returned HTTP {response.status}; check credentials, BLE activity and device status.'
                )
            raw = response.read(4097)
            if len(raw) > 4096:
                raise OtaError('Device response exceeded the diagnostic limit.')
            value = json.loads(raw)
            if not isinstance(value, dict):
                raise OtaError('Invalid device response.')
            return value

    def status(self):
        return self.request('GET', '/ota/status')


def upload(client, data, wait=60, progress=None):
    image = validate_image(data)
    if progress:
        progress.message('Checking device identity and boot status...')
    before = client.status()
    current = before.get('partition')
    if (
        before.get('board') != BOARD
        or current not in ('ota_0', 'ota_1')
        or before.get('boot_confirmed') is not True
        or before.get('reboot_pending')
    ):
        raise OtaError('Device must report a healthy, confirmed T8 boot before updating.')
    expected = 'ota_1' if current == 'ota_0' else 'ota_0'
    options = {'progress': progress} if progress else {}
    accepted = client.request('POST', '/ota/upload', data, {'X-Batdog-SHA256': image['sha256']}, **options)
    if accepted.get('accepted') is not True:
        raise OtaError('Device did not acknowledge the upload.')
    deadline = time.monotonic() + wait
    if progress:
        progress.message(f'Image accepted. Waiting for restart and boot confirmation (up to {wait:g} s)...')
    while time.monotonic() < deadline:
        time.sleep(1)
        if progress:
            progress.waiting(wait - max(0, deadline - time.monotonic()), wait)
        try:
            after = client.status()
        except (OSError, http.client.HTTPException):
            continue
        if after.get('board') != BOARD or after.get('partition') not in (current, expected):
            raise OtaError('Unexpected board or application slot after upload; inspect USB diagnostics.')
        if after['partition'] == current:
            continue
        if after.get('image_digest') != image['image_digest'] or after.get('firmware') != image['version']:
            raise OtaError('Device booted an unexpected image; inspect USB diagnostics.')
        if after.get('boot_confirmed') is True:
            if progress:
                progress.message('New firmware boot confirmed.')
            return after
    raise OtaError(
        'Upload accepted but the new boot was not confirmed; inspect status/USB for rollback or recovery.'
    )


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command', choices=('setup', 'trust', 'forget', 'serial-status', 'status', 'upload'))
    parser.add_argument('--port', default='COM4')
    parser.add_argument(
        '--trust', type=Path, default=DEFAULT_TRUST, help='USB-enrolled public certificate and salt'
    )
    parser.add_argument('--url', help='HTTPS device origin')
    parser.add_argument('--image', type=Path, default=DEFAULT_BUILD / 'batdog.bin')
    args = parser.parse_args(argv)
    if args.command in ('status', 'upload') and not args.url:
        parser.error('--url https://<device-ip> is required')
    try:
        if args.command == 'setup':
            password = password_prompt(confirm=True)
            usb_setup(args.port, args.trust, password)
            del password
            print('OTA credentials saved; device rebooted. Public certificate pin saved to:', args.trust)
        elif args.command in ('trust', 'forget', 'serial-status'):
            with open_serial(args.port) as connection:
                session = SerialSession(connection, PrivateTranscript())
                synchronize(session)
                if args.command == 'trust':
                    save_trust(args.trust, export_trust(session))
                    print('Public device certificate pin saved to:', args.trust)
                elif args.command == 'forget':
                    session.send('ota forget')
                    if serial_response(session, 'ota_forgotten ') != 'saved':
                        raise OtaError('OTA identity removal failed.')
                    session.request('reboot', 'rebooting')
                    session.wait_for(lambda line: line.startswith('ready '), timeout=15)
                    print(
                        'OTA identity removed; HTTPS updates disabled until setup. Wi-Fi and registry retained.'
                    )
                else:
                    session.send('ota status')
                    print(json.dumps(json.loads(serial_response(session, 'ota_status ')), indent=2))
        else:
            trust = validate_trust(json.loads(args.trust.read_text(encoding='utf-8')))
            data = args.image.read_bytes() if args.command == 'upload' else None
            if data is not None:
                validate_image(data)  # Reject wrong files before prompting/network I/O.
            client = Client(args.url, trust)
            if data is not None:
                progress = UploadProgress()
                try:
                    result = upload(client, data, progress=progress)
                finally:
                    progress.finish()
            else:
                result = client.status()
            # Fixed diagnostics only; do not echo arbitrary server text.
            fields = (
                'firmware',
                'board',
                'image_digest',
                'partition',
                'boot_confirmed',
                'configured',
                'https_ready',
                'restart_required',
                'updating',
                'reboot_pending',
                'uptime_ms',
                'heap_free',
                'heap_min',
                'largest_free_block',
                'reset_reason',
            )
            print(json.dumps({k: result.get(k) for k in fields}, indent=2))
            if data is not None:
                print('PASS: uploaded image booted and passed local startup confirmation.')
        return 0
    except KeyboardInterrupt:
        print('OTA operation cancelled. An accepted update may still reboot; check status.', file=sys.stderr)
        return 130
    except Exception as error:
        print(
            str(error)
            if isinstance(error, OtaError)
            else f'OTA operation failed ({type(error).__name__}); check the device, trust file and connection.',
            file=sys.stderr,
        )
        return 1


if __name__ == '__main__':
    raise SystemExit(main())
