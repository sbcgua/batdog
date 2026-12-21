import contextlib
import io
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import Mock, patch

from tools import heap_watch


def status(uptime, free, minimum):
    return f'status board=ttgo-t8 uptime_ms={uptime} heap_free={free} heap_min={minimum}'


class HeapWatchTests(unittest.TestCase):
    def test_interleaved_log_and_attempts(self):
        session = Mock()
        session.line_until.side_effect = [
            'private unrelated output',
            'I (111) monitor: Operation 8 started: refresh private name attempt=1',
            'I (221) monitor: Operation 8 result=connect_failed duration_ms=110',
            'I (225) monitor: Operation 9 started: scan  attempt=1',
            'I (430) monitor: Operation 9 result=private duration_ms=205',
            'I (1222) monitor: Operation 8 started: refresh private name attempt=2',
            'I (1555) monitor: Operation 8 result=ok duration_ms=333',
            status(1600, 60000, 19000),
        ]
        row = heap_watch.sample(session)
        session.send.assert_called_once_with('status')
        self.assertNotIn('private', json.dumps(row))
        events = row['events']
        self.assertEqual(events[0], dict(log_ms=111, operation=8, kind='refresh', attempt=1))
        self.assertEqual(events[1]['result'], 'connect_failed')
        self.assertEqual(events[2]['kind'], 'scan')
        self.assertEqual(events[3]['result'], 'other_error')
        self.assertEqual(events[4]['attempt'], 2)
        self.assertEqual(events[5], dict(log_ms=1555, operation=8, result='ok', duration_ms=333))

    def test_sampling_recovery_reset_and_slow_reply(self):
        clock = [0.0]
        starts = []

        def advance(delay):
            clock[0] += delay

        rows = iter(
            [
                status(9000, 61000, 13000),
                status(9500, 18000, 9000),
                status(10500, 61000, 9000),
                status(300, 60000, 8500),
            ]
        )

        def receive(deadline):
            starts.append(clock[0])
            if len(starts) == 2:
                advance(0.7)
            return next(rows)

        session = Mock()
        session.line_until.side_effect = receive
        output, log = io.StringIO(), io.StringIO()
        with patch.object(heap_watch.time, 'monotonic', lambda: clock[0]), patch.object(
            heap_watch.time, 'sleep', advance
        ), contextlib.redirect_stdout(log):
            self.assertEqual(heap_watch.record(session, output, 2.5), 1)
        self.assertEqual(starts, [0, 0.5, 1.5, 2])
        samples = [json.loads(line) for line in output.getvalue().splitlines()]
        self.assertTrue(samples[1]['new_minimum'])
        self.assertEqual(samples[2]['heap_free'], 61000)
        self.assertTrue(samples[3]['reset'])
        summary = json.loads(log.getvalue())
        self.assertEqual(summary['observed_resets'], 1)
        self.assertEqual(summary['new_minima'], 1)
        self.assertEqual(summary['sampled_low'], 18000)

    def test_usb_commands_anonymity_and_timeout(self):
        connection = Mock()
        connection.in_waiting = 512
        connection.read.side_effect = [
            b'private boot output\npong sync-1234\r\n',
            b'status board=ttgo-t8 uptime_ms=12',
            b'34 heap_free=57000 heap_min=26000\r\n',
            b'status board=other private\n',
            TimeoutError('private'),
        ]
        logs = io.StringIO()
        with tempfile.TemporaryDirectory() as directory, patch.object(
            heap_watch.device, 'DEFAULT_BUILD', Path(directory)
        ), patch.object(heap_watch.device, 'open_serial') as port, patch.object(
            heap_watch.device.secrets, 'token_hex', return_value='1234'
        ), contextlib.redirect_stdout(logs), contextlib.redirect_stderr(logs):
            port.return_value.__enter__.return_value = connection
            self.assertEqual(heap_watch.main(['--port', 'test', '--duration', '3']), 1)
            port.assert_called_once_with('test')
            port.return_value.__exit__.assert_called_once()
            (path,) = Path(directory).glob('heap-*.jsonl')
            raw = path.read_text()
            self.assertEqual(json.loads(raw)['uptime_ms'], 1234)
            self.assertNotIn('private', raw + logs.getvalue())
            self.assertIn('TimeoutError', logs.getvalue())
            self.assertEqual(
                [c.args[0] for c in connection.write.call_args_list],
                [b'ping sync-1234\n', b'status\n', b'status\n'],
            )

    def test_duration_checked_before_opening(self):
        with patch.object(heap_watch.device, 'open_serial') as port, contextlib.redirect_stderr(
            io.StringIO()
        ):
            with self.assertRaises(SystemExit):
                heap_watch.main(['--port', 'test', '--duration', '0'])
            port.assert_not_called()


if __name__ == '__main__':
    unittest.main()
