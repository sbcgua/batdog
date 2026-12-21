"""Record concurrent read-only monitor HTTP and pinned OTA HTTPS samples."""

import argparse
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone
import http.client
import json
import math
from pathlib import Path
import re
import sys
import time

try:
    from . import ota
except ImportError:
    import ota


# Only firmware constants may leave memory. The same records include user aliases.
OPERATION_ERRORS = (
    'ble_not_synced',
    'scan_start_failed',
    'scan_timeout_or_reset',
    'connect_failed',
    'service_discovery_failed',
    'ffe0_service_missing',
    'characteristic_discovery_failed',
    'required_characteristics_missing',
    'descriptor_discovery_failed',
    'rx_cccd_missing',
    'notification_subscribe_failed',
    'status_write_failed',
    'response_timeout_or_disconnect',
    'disconnect_cleanup_failed_reboot_required',
    'error ble_cleanup_fault_reboot_required',
    'error ble_unavailable',
    'error ble_queue_full',
    'invalid_frame',
    'implausible_pack_values',
    'implausible_cell_values',
    'not_a_4s_profile',
    'pack_cell_voltage_mismatch',
    'no_valid_sample',
    'registry_full',
    'storage_failed',
)
CLEANUP_ERRORS = (
    'connect_cancel_timeout',
    'disconnect_timeout',
    'disconnect_start_failed',
    'scan_cancel_failed',
)


def operation_errors(operations):
    # Wait for the final outcome, including successful retries. Firmware keeps 24 jobs.
    events = {}
    for job in operations[:24]:
        if not isinstance(job, dict):
            continue
        job_id, kind, state = job.get('id'), job.get('kind'), job.get('state')
        if (
            type(job_id) is not int
            or not 1 <= job_id <= 0xFFFFFFFF
            or kind not in ('scan', 'register', 'refresh')
        ):
            continue
        if state != 'error' and not (state in ('done', 'cancelled') and job.get('retry_error')):
            continue
        event = {'id': job_id, 'kind': kind, 'state': state}
        for key in ('error', 'retry_error'):
            value = job.get(key)
            if value:
                event[key] = value if value in OPERATION_ERRORS else 'other_error'
        for key in ('attempts', 'duration_ms'):
            value = job.get(key)
            if type(value) is int and 0 <= value <= 0xFFFFFFFF:
                event[key] = value
        if type(job.get('scheduled')) is bool:
            event['scheduled'] = job['scheduled']
        events[job_id] = event
    return events


def number(value):
    if type(value) is not int or value < 0:
        raise ValueError
    return value


def flag(value):
    if type(value) is not bool:
        raise ValueError
    return value


def status_metrics(client):
    status = client.status()
    metrics = {
        key: number(status[key])
        for key in ('uptime_ms', 'heap_free', 'heap_min', 'largest_free_block', 'reset_reason')
    }
    metrics['boot_confirmed'] = flag(status['boot_confirmed'])
    if not re.fullmatch(r'[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}', status['firmware']) or not re.fullmatch(
        r'[0-9a-f]{64}', status['image_digest']
    ):
        raise ValueError
    metrics.update(firmware=status['firmware'], image_digest=status['image_digest'])
    for key in (
        'http_stack_min',
        'ble_stack_min',
        'https_stack_min',
        'main_stack_min',
        'state_heap_min',
        'state_block_min',
        'state_build_max_us',
        'state_failures',
    ):
        if status.get(key) is not None:
            metrics[key] = number(status[key])
    return metrics


def state_metrics(host, previous):
    connection = http.client.HTTPConnection(host, 80, timeout=8)
    try:
        connection.request('GET', '/api/state')
        response = connection.getresponse()
        raw = response.read(65537)
        if response.status != 200 or len(raw) > 65536:
            return {'status': response.status, 'error': 'http' if response.status != 200 else 'oversized'}
    finally:
        connection.close()

    state = json.loads(raw)
    for key in ('batteries', 'operations', 'discovered'):
        if not isinstance(state[key], list):
            raise ValueError
    uptime = number(state['uptime_ms'])
    metrics = {
        'bytes': len(raw),
        'uptime_ms': uptime,
        'heap_free': number(state['heap_free']),
        'available': flag(state['available']),
        'ble_busy': flag(state['ble_busy']),
        'ble_faulted': flag(state['ble_faulted']),
        'batteries': len(state['batteries']),
        'operations': len(state['operations']),
        'discovered': len(state['discovered']),
        'ok': 0,
        'error_checks': 0,
        'never': 0,
        'failed_with_sample': 0,
        'dropped_samples': 0,
        'verified_retained': 0,
        'changed_samples': 0,
    }
    # Keep identifiers in memory only, for one successful snapshot across polls.
    same_boot = uptime >= previous.get('uptime', 0)
    known = previous.get('samples', {}) if same_boot else {}
    samples = {}
    seen = set()
    for pack in state['batteries']:
        identity = pack['id']
        result = pack['last_check_result']
        if (
            not isinstance(identity, str)
            or not identity
            or identity in seen
            or result not in ('ok', 'error', 'never')
        ):
            raise ValueError
        seen.add(identity)
        if flag(pack['has_sample']):
            sample_ms = uptime - number(pack['age_ms'])
            values = (pack['soc_pct'], pack['current_a'], pack['voltage_v'])
            for value in values:
                if type(value) not in (int, float) or not math.isfinite(value):
                    raise ValueError
            samples[identity] = sample_ms, values
        elif result == 'ok':
            raise ValueError
        if result == 'error':
            if not pack['last_error'] or not flag(pack['stale']) or pack['estimate_hours'] is not None:
                raise ValueError
            metrics['error_checks'] += 1
            metrics['failed_with_sample'] += identity in samples
            metrics['dropped_samples'] += identity in known and identity not in samples
            if identity in samples:
                if pack['age_ms'] < number(pack['last_attempt_age_ms']):
                    raise ValueError
                # Snapshot uptime and per-pack age use separate clock reads.
                # Allow skew and leave a possible intervening success unclassified.
                if identity in known:
                    old_ms, old_values = known[identity]
                    if abs(samples[identity][0] - old_ms) <= 100:
                        if samples[identity][1] == old_values:
                            metrics['verified_retained'] += 1
                        else:
                            metrics['changed_samples'] += 1
        else:
            metrics[result] += 1
    errors = operation_errors(state['operations'])
    seen_errors = previous.get('error_ids', set()) if same_boot else set()
    new_errors = [event for job_id, event in errors.items() if job_id not in seen_errors]
    if new_errors:
        metrics['operation_errors'] = new_errors
    cleanup = state.get('ble_cleanup_error')
    if cleanup:
        metrics['ble_cleanup_error'] = cleanup if cleanup in CLEANUP_ERRORS else 'other_error'
    previous.update(uptime=uptime, samples=samples, error_ids=set(errors))
    return metrics


def measure(function, *args):
    start = time.monotonic()
    try:
        metrics = function(*args)
    except ota.OtaError:
        # Stop on a pin mismatch or authentication rejection. Do not keep retrying credentials.
        metrics = {'error': 'ota_rejected'}
    except (
        OSError,
        http.client.HTTPException,
        ValueError,
        KeyError,
        TypeError,
        RecursionError,
        OverflowError,
    ) as exc:
        metrics = {'error': type(exc).__name__}
    metrics['latency_ms'] = round((time.monotonic() - start) * 1000, 2)
    return metrics


def record(client, output, duration, interval, *, https_only=False):
    previous, last_uptime = {}, None
    last_failures = None
    summary = {
        'samples': 0,
        'failed_polls': 0,
        'observed_resets': 0,
        'dropped_samples': 0,
        'changed_samples': 0,
        'verified_retained': 0,
        'ble_busy_polls': 0,
        'mixed_polls': 0,
        'new_state_failures': 0,
    }
    deadline = time.monotonic() + duration
    with ThreadPoolExecutor(max_workers=2) as workers:
        while True:
            started = time.monotonic()
            utc = datetime.now(timezone.utc).isoformat()
            pending = workers.submit(measure, status_metrics, client)
            state = (
                None if https_only else workers.submit(measure, state_metrics, client.host, previous).result()
            )
            status = pending.result()
            if 'uptime_ms' in status:
                uptime = status['uptime_ms']
                if last_uptime is not None and uptime < last_uptime:
                    summary['observed_resets'] += 1
                    last_failures = 0
                last_uptime = uptime
                if 'state_failures' in status:
                    count = status['state_failures']
                    if last_failures is not None:
                        summary['new_state_failures'] += max(0, count - last_failures)
                    last_failures = count
            summary['samples'] += 1
            failed = 'error' in status or not status['boot_confirmed']
            if state is not None:
                failed |= 'error' in state or not state['available'] or state['ble_faulted']
                for key in ('dropped_samples', 'changed_samples', 'verified_retained'):
                    summary[key] += state.get(key, 0)
                summary['ble_busy_polls'] += state.get('ble_busy', False)
                summary['mixed_polls'] += bool(state.get('ok') and state.get('error_checks'))
            summary['failed_polls'] += failed
            row = {'utc': utc, 'http': state, 'https': status, 'totals': summary}
            print(json.dumps(row), file=output, flush=True)
            if status.get('error') == 'ota_rejected':
                print('OTA status rejected. Check the device, trust file and credentials.', file=sys.stderr)
                break
            # Skip missed intervals instead of issuing a burst after a slow request.
            now = time.monotonic()
            next_poll = started + (int((now - started) // interval) + 1) * interval
            if next_poll >= deadline:
                break
            time.sleep(next_poll - now)
            if time.monotonic() >= deadline:
                break
    print(json.dumps(summary))
    return int(
        any(
            summary[key]
            for key in (
                'failed_polls',
                'observed_resets',
                'dropped_samples',
                'changed_samples',
                'new_state_failures',
            )
        )
    )


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        '--url', required=True, help='HTTPS origin of the device, HTTP uses the same host on port 80'
    )
    parser.add_argument(
        '--trust', type=Path, default=ota.DEFAULT_TRUST, help='USB-enrolled public certificate and salt'
    )
    parser.add_argument(
        '--duration', type=int, default=300, help='Polling window in seconds, 1..604800 (default 300)'
    )
    parser.add_argument(
        '--interval', type=int, default=30, help='Seconds between polls, 2..3600 (default 30)'
    )
    parser.add_argument(
        '--https-only', action='store_true', help='Skip HTTP state to isolate HTTPS status traffic'
    )
    args = parser.parse_args(argv)
    if not 1 <= args.duration <= 604800 or not 2 <= args.interval <= 3600:
        parser.error('Use a duration of 1..604800 and an interval of 2..3600 seconds')
    try:
        trust = ota.validate_trust(json.loads(args.trust.read_text(encoding='utf-8')))
        client = ota.Client(args.url, trust, ota.password_prompt())
        stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')
        path = ota.ROOT / 'build/ttgo-t8' / f'soak-{stamp}.jsonl'
        path.parent.mkdir(parents=True, exist_ok=True)
        with path.open('x', encoding='utf-8') as output:
            print('Evidence:', path, flush=True)
            return record(client, output, args.duration, args.interval, https_only=args.https_only)
    except KeyboardInterrupt:
        print('Recorder stopped.', file=sys.stderr)
        return 130
    except Exception as exc:
        print(
            f'Recorder failed ({type(exc).__name__}). Check your trust file, device URL and output folder.',
            file=sys.stderr,
        )
        return 1


if __name__ == '__main__':
    raise SystemExit(main())
