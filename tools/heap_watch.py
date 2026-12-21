"""Sample T8 heap over USB twice a second without network traffic or a reboot command."""

import argparse
from datetime import datetime, timezone
import json
import re
import sys
import time

try:
    from . import device
    from .wifi import PrivateTranscript
except ImportError:
    import device
    from wifi import PrivateTranscript


STATUS = re.compile(r'status board=ttgo-t8 uptime_ms=(\d+) heap_free=(\d+) heap_min=(\d+)')
OPERATION = r'I \((\d+)\) monitor: Operation (\d+) '
START = re.compile(OPERATION + r'started: (refresh|scan|register) .* attempt=(\d+)')
RESULT = re.compile(OPERATION + r'result=(\S+) duration_ms=(\d+)')


def sample(session):
    # Keep only the monitor's timing and operation metadata. Start lines contain aliases.
    events = []
    session.send('status')
    deadline = time.monotonic() + 2
    while True:
        line = session.line_until(deadline)
        if match := STATUS.fullmatch(line):
            uptime, free, minimum = map(int, match.groups())
            return dict(uptime_ms=uptime, heap_free=free, heap_min=minimum, events=events)
        if match := START.fullmatch(line):
            stamp, job, kind, attempt = match.groups()
            events.append(dict(log_ms=int(stamp), operation=int(job), kind=kind, attempt=int(attempt)))
        elif match := RESULT.fullmatch(line):
            stamp, job, result, duration = match.groups()
            if result not in (
                'ok',
                'connect_failed',
                'response_timeout_or_disconnect',
                'disconnect_cleanup_failed_reboot_required',
                'ble_not_synced',
            ):
                result = 'other_error'
            events.append(
                dict(log_ms=int(stamp), operation=int(job), result=result, duration_ms=int(duration))
            )


def record(session, output, duration):
    previous = None
    summary = dict(samples=0, observed_resets=0, new_minima=0)
    end = time.monotonic() + duration
    while time.monotonic() < end:
        start = time.monotonic()
        utc = datetime.now(timezone.utc).isoformat()
        # Stop on timeout. A late untagged reply could otherwise become the next sample.
        row = sample(session)
        row['utc'] = utc
        row['latency_ms'] = round((time.monotonic() - start) * 1000, 2)
        if previous:
            if row['uptime_ms'] < previous['uptime_ms']:
                summary['observed_resets'] += 1
                row['reset'] = True
            elif row['heap_min'] < previous['heap_min']:
                summary['new_minima'] += 1
                row['new_minimum'] = True
        else:
            summary.update(
                first_free=row['heap_free'], first_min=row['heap_min'], sampled_low=row['heap_free']
            )
        summary['samples'] += 1
        summary['sampled_low'] = min(summary['sampled_low'], row['heap_free'])
        summary.update(last_free=row['heap_free'], last_min=row['heap_min'])
        print(json.dumps(row), file=output, flush=True)
        previous = row
        now = time.monotonic()
        next_poll = start + (int((now - start) / 0.5) + 1) * 0.5
        if next_poll >= end:
            break
        time.sleep(next_poll - now)
    print(json.dumps(summary))
    return int(bool(summary['observed_resets']))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', required=True)
    parser.add_argument('--duration', type=int, default=300, help='Seconds, 1..604800 (default 300)')
    args = parser.parse_args(argv)
    if not 1 <= args.duration <= 604800:
        parser.error('Use a duration of 1..604800 seconds')
    try:
        with device.open_serial(args.port) as connection:
            session = device.SerialSession(connection, PrivateTranscript())
            device.synchronize(session)
            stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')
            path = device.DEFAULT_BUILD / f'heap-{stamp}.jsonl'
            path.parent.mkdir(parents=True, exist_ok=True)
            with path.open('x', encoding='utf-8') as output:
                print('Evidence:', path, flush=True)
                return record(session, output, args.duration)
    except KeyboardInterrupt:
        print('Recorder stopped.', file=sys.stderr)
        return 130
    except Exception as exc:
        print(f'USB recorder stopped ({type(exc).__name__}). Check the port and board.', file=sys.stderr)
        return 1


if __name__ == '__main__':
    raise SystemExit(main())
