"""Mock both device connections. No network or hardware is needed."""

import contextlib
import io
import json
from pathlib import Path
import tempfile
import threading
import unittest
from unittest.mock import Mock, patch

from tools import soak


def status(uptime, **extra):
    return dict(
        uptime_ms=uptime,
        heap_free=39000,
        heap_min=22000,
        largest_free_block=32000,
        reset_reason=3,
        boot_confirmed=True,
        firmware='0.6.4',
        image_digest='a' * 64,
        **extra,
    )


def response(uptime, failed=False, cached=True, operations=None, cleanup=None, **extra):
    battery = {
        'id': 'private-id',
        'name': 'private-name',
        'last_check_result': 'error' if failed else 'ok',
        'last_error': 'private-error' if failed else '',
        'stale': failed,
        'estimate_hours': None,
        'has_sample': cached,
        'soc_pct': 70,
        'current_a': -4.6,
        'voltage_v': 12.8,
        'age_ms': uptime - 80,
        'last_attempt_age_ms': 20,
    }
    battery.update(extra)
    if not cached:
        battery.update(soc_pct=None, current_a=None, voltage_v=None, age_ms=None)
    state = dict(
        uptime_ms=uptime,
        heap_free=50000,
        available=True,
        ble_busy=True,
        ble_faulted=False,
        batteries=[battery],
        operations=[{}] * 24 if operations is None else operations,
        discovered=[{}] * 32,
    )
    if cleanup is not None:
        state['ble_cleanup_error'] = cleanup
    raw = json.dumps(state).encode()
    return Mock(status=200, read=Mock(return_value=raw))


class SoakTests(unittest.TestCase):
    def run_samples(self, states, statuses, duration=6, *, https_only=False):
        clock = [0.0]

        def advance(seconds):
            clock[0] += seconds

        client = Mock(host='device', status=Mock(side_effect=statuses))
        connection = Mock(getresponse=Mock(side_effect=states))
        logs, artifact = io.StringIO(), io.StringIO()
        with patch.object(
            soak.http.client, 'HTTPConnection', return_value=connection
        ) as connect, patch.object(soak.time, 'monotonic', side_effect=lambda: clock[0]), patch.object(
            soak.time, 'sleep', side_effect=advance
        ), contextlib.redirect_stdout(logs), contextlib.redirect_stderr(logs):
            code = soak.record(client, artifact, duration, 2, https_only=https_only)
        rows = [json.loads(line) for line in artifact.getvalue().splitlines()]
        self.assertNotIn('private-', artifact.getvalue() + logs.getvalue())
        self.assertEqual(connection.close.call_count, 0 if https_only else len(rows))
        if https_only:
            connect.assert_not_called()
        for call in connection.request.call_args_list:
            self.assertEqual(call.args, ('GET', '/api/state'))
        self.assertEqual(client.status.call_count, len(rows))
        return code, rows

    def test_https_only_skips_state_and_still_checks_status(self):
        code, rows = self.run_samples([], [status(100), status(2100), status(4100)], https_only=True)
        self.assertEqual(code, 0)
        self.assertTrue(all(row['http'] is None for row in rows))
        self.assertEqual(rows[-1]['totals']['samples'], 3)
        code, rows = self.run_samples([], [status(9000), TimeoutError(), status(100)], https_only=True)
        self.assertEqual(code, 1)
        self.assertEqual(rows[-1]['totals']['failed_polls'], 1)
        self.assertEqual(rows[-1]['totals']['observed_resets'], 1)
        code, rows = self.run_samples([], [soak.ota.OtaError('private-rejection')], https_only=True)
        self.assertEqual(code, 1)
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0]['https']['error'], 'ota_rejected')

    def test_retained_sample_and_optional_stacks(self):
        code, rows = self.run_samples(
            [response(100), response(2100, failed=True), response(4100)],
            [
                status(110),
                status(2100, http_stack_min=800, main_stack_min=None, private='private-secret'),
                status(4150, https_stack_min=700, ble_stack_min=900, main_stack_min=1000),
            ],
        )
        self.assertEqual(code, 0)
        self.assertEqual(len(rows), 3)
        self.assertEqual(rows[1]['http']['failed_with_sample'], 1)
        self.assertEqual(rows[1]['http']['error_checks'], 1)
        self.assertEqual(rows[1]['http']['operations'], 24)
        self.assertEqual(rows[1]['http']['discovered'], 32)
        self.assertTrue(rows[1]['http']['ble_busy'])
        self.assertGreater(rows[1]['http']['bytes'], 0)
        self.assertEqual(rows[1]['https']['heap_min'], 22000)
        self.assertEqual(rows[1]['https']['http_stack_min'], 800)
        self.assertNotIn('main_stack_min', rows[1]['https'])
        self.assertEqual(rows[2]['https']['main_stack_min'], 1000)
        self.assertEqual(rows[2]['https']['image_digest'], 'a' * 64)
        self.assertEqual(rows[2]['totals']['verified_retained'], 1)
        self.assertEqual(rows[2]['totals']['ble_busy_polls'], 3)

    def test_changed_cached_value_and_intervening_success(self):
        code, rows = self.run_samples(
            [
                response(100),
                response(2100, failed=True, current_a=8),
                response(4100, failed=True, age_ms=500),
            ],
            [status(100), status(2100), status(4100)],
        )
        self.assertEqual(code, 1)
        self.assertEqual(rows[1]['http']['changed_samples'], 1)
        self.assertEqual(rows[2]['http']['changed_samples'], 0)
        self.assertEqual(rows[2]['totals']['changed_samples'], 1)
        self.assertEqual(rows[2]['totals']['verified_retained'], 0)

    def test_new_operation_errors_include_retry_outcome_and_reset(self):
        failed = dict(
            id=1,
            kind='refresh',
            state='error',
            error='disconnect_cleanup_failed_reboot_required',
            retry_error='connect_failed',
            attempts=2,
            duration_ms=11800,
            scheduled=True,
        )
        retry = dict(
            id=2,
            kind='register',
            state='queued',
            error='',
            retry_error='connect_failed',
            name='private-name',
            attempts=1,
            scheduled=False,
        )
        recovered = dict(retry, state='done', attempts=2, duration_ms=2500)
        history = [dict(failed, name='private-name', address='private-address'), recovered]
        code, rows = self.run_samples(
            [
                response(9000, operations=[failed, retry], cleanup=''),
                response(11000, operations=history, cleanup='disconnect_timeout'),
                response(13000, operations=history),
                response(100, operations=[failed]),
            ],
            [status(9000), status(11000), status(13000), status(100)],
            duration=8,
        )
        self.assertEqual(code, 1)
        self.assertEqual(rows[-1]['totals']['observed_resets'], 1)
        self.assertEqual(rows[-1]['totals']['failed_polls'], 0)
        self.assertEqual(rows[0]['http']['operation_errors'], [failed])
        self.assertNotIn('ble_cleanup_error', rows[0]['http'])
        self.assertEqual(rows[1]['http']['ble_cleanup_error'], 'disconnect_timeout')
        self.assertEqual(
            rows[1]['http']['operation_errors'],
            [
                dict(
                    id=2,
                    kind='register',
                    state='done',
                    attempts=2,
                    duration_ms=2500,
                    scheduled=False,
                    retry_error='connect_failed',
                )
            ],
        )
        self.assertNotIn('operation_errors', rows[2]['http'])
        self.assertEqual(rows[3]['http']['operation_errors'], [failed])

    def test_operation_evidence_is_bounded_and_anonymous(self):
        job = dict(
            id=3,
            kind='scan',
            state='error',
            name='private-name',
            error='private-error',
            retry_error=['private-error'],
            scheduled='private-flag',
            attempts=True,
            duration_ms=2**32,
        )
        malformed = [
            None,
            {},
            dict(job, id='private-id'),
            dict(job, id=True),
            dict(job, id=2**32),
            dict(job, kind='private-kind'),
            dict(job, state='private-state'),
        ]
        full = [dict(job, id=i, error='scan_timeout_or_reset', retry_error='') for i in range(1, 27)]
        code, rows = self.run_samples(
            [
                response(100, operations=malformed + [job], cleanup='private-cleanup'),
                response(2100, operations=[]),
                response(4100, operations=full),
            ],
            [status(100), status(2100), status(4100)],
        )
        self.assertEqual(code, 0)
        self.assertEqual(
            rows[0]['http']['operation_errors'],
            [dict(id=3, kind='scan', state='error', error='other_error', retry_error='other_error')],
        )
        self.assertEqual(rows[0]['http']['ble_cleanup_error'], 'other_error')
        self.assertNotIn('operation_errors', rows[1]['http'])
        self.assertEqual(len(rows[2]['http']['operation_errors']), 24)
        self.assertEqual(rows[2]['http']['operation_errors'][0]['error'], 'scan_timeout_or_reset')

    def test_dropped_sample_and_uptime_drop(self):
        code, rows = self.run_samples(
            [
                response(9000),
                response(11000, failed=True, cached=False),
                response(100, failed=True, cached=False),
            ],
            [status(9010), status(11010), status(110)],
        )
        self.assertEqual(code, 1)
        self.assertEqual(rows[1]['http']['dropped_samples'], 1)
        self.assertEqual(rows[2]['totals']['observed_resets'], 1)
        self.assertEqual(rows[2]['totals']['dropped_samples'], 1)

    def test_state_failures_since_first_poll_include_other_clients(self):
        code, rows = self.run_samples(
            [response(100), response(2100), response(4100)],
            [
                status(100, state_failures=3),
                status(2100, state_failures=3),
                status(
                    4100,
                    state_failures=4,
                    state_block_min=12000,
                    state_heap_min=15000,
                    state_build_max_us=5500,
                ),
            ],
        )
        self.assertEqual(code, 1)
        self.assertEqual(rows[1]['totals']['new_state_failures'], 0)
        self.assertEqual(rows[2]['totals']['new_state_failures'], 1)
        self.assertEqual(rows[2]['https']['state_block_min'], 12000)
        self.assertEqual(rows[2]['https']['state_heap_min'], 15000)
        self.assertEqual(rows[2]['https']['state_build_max_us'], 5500)

    def test_network_failures_and_incomplete_response_survive_until_next_poll(self):
        code, rows = self.run_samples(
            [Mock(status=200, read=Mock(return_value=b'{"batteries":[]}')), response(3000), response(5000)],
            [status(5000), TimeoutError('private-host'), status(510)],
        )
        self.assertEqual(code, 1)
        self.assertEqual(rows[0]['http']['error'], 'KeyError')
        self.assertEqual(rows[1]['https']['error'], 'TimeoutError')
        self.assertEqual(rows[2]['totals']['failed_polls'], 2)
        self.assertEqual(rows[2]['totals']['observed_resets'], 1)

    def test_rejected_status_stops_immediately(self):
        code, rows = self.run_samples([response(100)], [soak.ota.OtaError('private-error')])
        self.assertEqual(code, 1)
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0]['https']['error'], 'ota_rejected')

    def test_partial_cached_reading_oversized_and_unavailable_http(self):
        partial = response(1000, failed=True)
        state = json.loads(partial.read.return_value)
        del state['batteries'][0]['voltage_v']
        partial.read.return_value = json.dumps(state).encode()
        code, rows = self.run_samples(
            [
                partial,
                Mock(status=200, read=Mock(return_value=b'x' * 65537)),
                Mock(status=503, read=Mock(return_value=b'private-message')),
            ],
            [status(1000), status(3000), status(5000)],
        )
        self.assertEqual(code, 1)
        self.assertEqual([row['http']['error'] for row in rows], ['KeyError', 'oversized', 'http'])
        self.assertEqual(rows[-1]['http']['status'], 503)
        self.assertEqual(rows[-1]['totals']['failed_polls'], 3)

    def test_concurrent_gets_and_cli_artifact(self):
        barrier = threading.Barrier(2, timeout=3)

        def sample():
            barrier.wait()
            return status(100)

        def state():
            barrier.wait()
            return response(110)

        client = Mock(host='device', status=Mock(side_effect=sample))
        with tempfile.TemporaryDirectory() as directory, patch.object(
            soak.ota, 'DEFAULT_BUILD', Path(directory) / 'build/ttgo-t8'
        ), patch.object(soak.ota, 'validate_trust', return_value={}), patch.object(
            soak.ota, 'Client', return_value=client
        ) as create, patch.object(soak.ota, 'password_prompt', return_value='private-password'), patch.object(
            soak.http.client, 'HTTPConnection'
        ) as connection, contextlib.redirect_stdout(io.StringIO()):
            connection.return_value.getresponse.side_effect = state
            path = Path(directory) / 'trust.json'
            path.write_text('{}')
            self.assertEqual(
                soak.main(['--url', 'https://device', '--trust', str(path), '--duration', '1']), 0
            )
            create.assert_called_once_with('https://device', {}, 'private-password')
            connection.assert_called_once_with('device', 80, timeout=8)
            (artifact,) = (Path(directory) / 'build/ttgo-t8').glob('soak-*.jsonl')
            self.assertEqual(json.loads(artifact.read_text())['totals']['samples'], 1)

    def test_argument_bounds_before_prompt(self):
        with patch.object(soak.ota, 'password_prompt') as prompt, contextlib.redirect_stderr(io.StringIO()):
            for flag, value in (
                ('--duration', '0'),
                ('--duration', '604801'),
                ('--interval', '1'),
                ('--interval', '3601'),
            ):
                with self.subTest(flag=flag, value=value), self.assertRaises(SystemExit):
                    soak.main(['--url', 'https://device', flag, value])
            prompt.assert_not_called()


if __name__ == '__main__':
    unittest.main()
