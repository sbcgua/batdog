"""Check a running Batdog HTTP monitor without changing its saved batteries."""

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

ROOT = Path(__file__).resolve().parent.parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--url', required=True, help='Monitor address, for example http://ESP_IP')
    parser.add_argument('--timeout', type=float, default=90, help='Bounded scan/job wait, 1..180 seconds')
    args = parser.parse_args()
    parsed = urllib.parse.urlsplit(args.url)
    if (
        parsed.scheme != 'http'
        or not parsed.hostname
        or parsed.username
        or parsed.password
        or parsed.path not in ('', '/')
        or parsed.query
        or parsed.fragment
        or not 1 <= args.timeout <= 180
    ):
        parser.error('Use a plain HTTP monitor origin and timeout in 1..180 seconds')
    origin = args.url.rstrip('/')
    # A LAN monitor should not be sent through an inherited corporate/web proxy.
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')
    evidence = ROOT / 'build/ttgo-t8' / ('http-check-' + stamp + '.json')
    evidence.parent.mkdir(parents=True, exist_ok=True)
    report = {
        'started_utc': datetime.now(timezone.utc).isoformat(),
        'passed': False,
        'checks': [],
        'scan_observations': [],
    }

    def request(path, body=None, headers=None, expected=200, case=None):
        started = time.monotonic()
        operation = urllib.request.Request(origin + path, data=body, headers=headers or {})
        check = {
            'case': case or path,
            'path': path,
            'method': operation.get_method(),
            'request_bytes': len(body) if body else 0,
            'expected_status': expected,
            'status': None,
        }
        report['checks'].append(check)
        try:
            try:
                response = opener.open(operation, timeout=8)
            except urllib.error.HTTPError as error:
                response = error
            with response:
                check['status'] = code = response.code
                data = response.read(65537)
                received_headers = dict(response.headers)
        except OSError as error:
            check['error'] = str(error)
            raise
        finally:
            check['latency_ms'] = round((time.monotonic() - started) * 1000, 2)
        latency = round((time.monotonic() - started) * 1000, 2)
        if code != expected or len(data) > 65536:
            raise ValueError(f'{path}: expected HTTP {expected}, received {code}')
        return data, received_headers, latency

    headers = {'Content-Type': 'application/json', 'X-Batdog-Request': '1'}
    try:
        for route, name in [
            ('/', 'index.html'),
            ('/app.js', 'app.js'),
            ('/style.css', 'style.css'),
            ('/favicon.ico', 'favicon.ico'),
        ]:
            data, received_headers, _ = request(route)
            source = (ROOT / 'main/web' / name).read_bytes()
            if (
                data != source
                if name.endswith('.ico')
                else data.replace(b'\r\n', b'\n') != source.replace(b'\r\n', b'\n')
            ):
                raise ValueError(f'{route}: embedded asset differs from this checkout')
            if not received_headers.get('Content-Security-Policy'):
                raise ValueError(f'{route}: missing content-security header')
        initial = json.loads(request('/api/state')[0])
        if not initial.get('available') or not isinstance(initial.get('batteries'), list):
            raise ValueError('Registry unavailable or invalid overview response')
        if len(initial['batteries']) > 10:
            raise ValueError('Registry exceeds its documented capacity')
        report['firmware'] = initial['firmware']
        report['registered_batteries'] = len(initial['batteries'])
        for battery in initial['batteries']:
            detail = json.loads(request('/api/batteries/' + battery['id'])[0])
            if detail['id'] != battery['id']:
                raise ValueError('Detail identity differs from overview')
            if not detail['has_sample'] and any(
                detail.get(key) is not None for key in ('soc_pct', 'voltage_v', 'current_a')
            ):
                raise ValueError('Unknown telemetry must use null values')
        request('/api/unknown', expected=404)
        request('/api/scan', b'{}', {'Content-Type': 'application/json'}, 403, 'missing_action_header')
        request(
            '/api/scan',
            b'{}',
            {'Content-Type': 'text/plain', 'X-Batdog-Request': '1'},
            415,
            'wrong_content_type',
        )
        request('/api/scan', b'x' * 513, headers, 413, 'oversized_json')
        request('/api/scan', b'null', headers, 400)
        request('/api/scan', b'{} trailing', headers, 400)
        request('/api/register', b'{}', headers, 400)
        job_id = json.loads(request('/api/scan', b'{}', headers, 202)[0])['operation']
        duplicate = json.loads(request('/api/scan', b'{}', headers, 202)[0])['operation']
        if job_id != duplicate:
            raise ValueError(
                'Scan requests did not share an active operation; retry with no other scan running'
            )
        report['deduplicated_scan_id'] = job_id
        deadline = time.monotonic() + args.timeout
        while True:
            data, _, latency = request('/api/state')
            state = json.loads(data)
            job = next(item for item in state['operations'] if item['id'] == job_id)
            report['scan_observations'].append(
                {'state': job['state'], 'latency_ms': latency, 'heap_free': state['heap_free']}
            )
            if job['state'] in ('done', 'error'):
                break
            if time.monotonic() >= deadline:
                raise TimeoutError('Scan job did not finish within the check window')
            time.sleep(0.3)
        if job['state'] != 'done':
            raise ValueError('Scan job failed: ' + job.get('error', 'unknown error'))
        report['scan_result'] = state
        report['maximum_get_latency_ms'] = max(item['latency_ms'] for item in report['scan_observations'])
        report['passed'] = True
        print(
            f"PASS: HTTP assets, cached state/details, request validation, scan deduplication, and responsive polling. Firmware {state['firmware']}."
        )
        print(
            f"Likely batteries found: {len(state['discovered'])}; maximum polling response: {report['maximum_get_latency_ms']} ms."
        )
    except (OSError, ValueError, KeyError, StopIteration) as error:
        report['error'] = str(error)
        location = ''
        if report['checks']:
            failed = report['checks'][-1]
            location = f" at {failed['case']} ({failed['method']} {failed['path']}, {failed['request_bytes']} bytes; expected {failed['expected_status']})"
        print('HTTP check failed' + location + ': ' + str(error), file=sys.stderr)
    finally:
        report['finished_utc'] = datetime.now(timezone.utc).isoformat()
        evidence.write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
        print('Evidence: ' + str(evidence), flush=True)
    return 0 if report['passed'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
