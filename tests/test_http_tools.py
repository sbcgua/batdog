"""HTTP checker regression: preserve the exact failing request, never pass a reset."""

import contextlib
import io
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import urllib.error

from tools import check_http


class Response(io.BytesIO):
    def __init__(self, data, status=200):
        super().__init__(data)
        self.code = status
        self.headers = {'Content-Security-Policy': "default-src 'self'"}


class CheckerTests(unittest.TestCase):
    def run_check(self, reset):
        (check_http.ROOT / 'build').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=check_http.ROOT / 'build') as directory:
            root = Path(directory)
            web = root / 'main/web'
            web.mkdir(parents=True)
            for name in ('index.html', 'app.js', 'style.css', 'favicon.ico'):
                (web / name).write_bytes(b'\0\0\1\0\r\n\xff' if name.endswith('.ico') else name.encode())

            class Opener:
                def open(self, request, timeout):
                    route = request.selector
                    if request.get_method() == 'GET' and route in (
                        '/',
                        '/app.js',
                        '/style.css',
                        '/favicon.ico',
                    ):
                        name = 'index.html' if route == '/' else route[1:]
                        return Response((web / name).read_bytes())
                    if route == '/api/state':
                        return Response(
                            json.dumps(
                                {
                                    'firmware': 'fixture',
                                    'available': True,
                                    'batteries': [],
                                    'heap_free': 90000,
                                    'discovered': [],
                                    'operations': [{'id': 1, 'state': 'done'}],
                                }
                            ).encode()
                        )
                    status = None
                    if route == '/api/unknown':
                        status = 404
                    elif request.get_header('X-batdog-request') != '1':
                        status = 403
                    elif request.get_header('Content-type') != 'application/json':
                        status = 415
                    elif len(request.data) == 513:
                        if reset:
                            raise ConnectionResetError(10054, 'connection forcibly closed')
                        status = 413
                    elif route == '/api/register' or request.data != b'{}':
                        status = 400
                    if status:
                        raise urllib.error.HTTPError(
                            request.full_url, status, 'fixture', {}, io.BytesIO(b'{"error":"fixture"}')
                        )
                    return Response(b'{"operation":1}', 202)

            output = io.StringIO()
            with patch.object(check_http, 'ROOT', root), patch.object(
                check_http.urllib.request, 'build_opener', return_value=Opener()
            ), patch('sys.argv', ['check_http', '--url', 'http://192.0.2.1']), contextlib.redirect_stdout(
                output
            ), contextlib.redirect_stderr(output):
                code = check_http.main()
            (evidence,) = (root / 'build/ttgo-t8').glob('http-check-*.json')
            return code, json.loads(evidence.read_text()), output.getvalue()

    def test_reset_is_failure_and_records_oversized_request_before_open(self):
        code, report, output = self.run_check(reset=True)
        self.assertEqual(code, 1)
        self.assertFalse(report['passed'])
        failed = report['checks'][-1]
        self.assertEqual(failed['case'], 'oversized_json')
        self.assertEqual(failed['method'], 'POST')
        self.assertEqual(failed['request_bytes'], 513)
        self.assertEqual(failed['expected_status'], 413)
        self.assertIsNone(failed['status'])
        self.assertIn('10054', failed['error'])
        self.assertIn('oversized_json', output)

    def test_expected_http_error_responses_continue_to_scan_checks(self):
        code, report, output = self.run_check(reset=False)
        self.assertEqual(code, 0)
        self.assertTrue(report['passed'])
        (oversized,) = [item for item in report['checks'] if item['case'] == 'oversized_json']
        self.assertEqual(oversized['status'], 413)
        self.assertEqual(report['deduplicated_scan_id'], 1)
        self.assertIn('PASS:', output)


if __name__ == '__main__':
    unittest.main()
