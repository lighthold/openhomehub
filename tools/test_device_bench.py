"""Replay USB samples against the same validation, comparison and cleanup path as a board."""
from contextlib import redirect_stdout
import io
import json
import unittest
from unittest.mock import patch

if __package__:
    from . import device_bench as bench
else:
    import device_bench as bench


def sample(second, **changes):
    return dict({"ms": second * 1000, "fw": "0.9-dev.012abcd", "board": "orb", "hub": True,
                 "models": "deadcafe", "mic_frames": 50 * second, "mic_drops": 0, "speaker_drops": 0,
                 "wake_drops": 0, "wake_frames": 100 * second, "wake_max_us": 2000, "loop_max_us": 12000,
                 "display_max_us": 8000, "heap_free": 100000, "heap_largest": 64000,
                 "psram_free": 12000000, "turns": 0, "first_audio_max_ms": 0}, **changes)


class Port:
    def __init__(self, *samples):
        self.samples = iter(samples)
        self.commands = []

    def reset_input_buffer(self):
        self.lines = []

    def write(self, data):
        self.commands.append(data)
        reply = {b"BENCH RESET\n": b"reset", b"BENCH STOP\n": b"stopped"}.get(data)
        if not reply:
            assert data == b"BENCH?\n"
            reply = json.dumps(next(self.samples)).encode()
        self.lines.extend([b"unrelated serial log\n", b"[bench] " + reply[:3], reply[3:] + b"\n"])

    def read_until(self, size):
        return self.lines.pop(0)


class BenchmarkTest(unittest.TestCase):
    def setUp(self):
        self.output = io.StringIO()
        out = redirect_stdout(self.output)
        out.__enter__()
        self.addCleanup(out.__exit__, None, None, None)

    def collect(self, *samples, workload="idle"):
        port = Port(*samples)
        with patch.object(bench.time, "sleep"):
            try:
                return bench.collect(port, workload, len(samples))
            finally:
                self.assertEqual(port.commands, [b"BENCH RESET\n"] + [b"BENCH?\n"] * len(samples) + [b"BENCH STOP\n"])

    def test_fragmented_samples_keep_minima_and_discard_logs(self):
        run = self.collect(sample(1, heap_largest=25000), sample(2))
        self.assertEqual(run["min_bytes"]["heap_largest"], 25000)
        self.assertEqual(run["last"], sample(2))
        self.assertNotIn("unrelated", json.dumps(run) + self.output.getvalue())
        self.assertEqual(bench.summarize(run, None, None), 0)

    def test_invalid_or_incomplete_runs_stop_measurement(self):
        for changes in ({"ms": 1000}, {"hub": False}, {"models": "1234"}, {"mic_frames": 1},
                        {"wake_max_us": 1}, {"heap_largest": 100001}, {"turns": 1}, {"wake_frames": False},
                        {"extra": "log"}, {"first_audio_max_ms": 2}):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                self.collect(sample(1), sample(2, **changes))
        with self.assertRaises(ValueError):
            self.collect(sample(1), workload="voice")

    def test_comparison_requires_matching_workloads_and_settings_but_allows_new_firmware(self):
        base = self.collect(sample(1))
        self.assertEqual(bench.summarize(self.collect(sample(1, fw="0.9")), base, 0), 0)
        for changes in ({"board": "cube"}, {"models": "1234"}, {"hub": False}):
            with self.assertRaises(ValueError):
                bench.summarize(self.collect(sample(1, **changes)), base, None)
        with self.assertRaises(ValueError):
            bench.validate_run(base, "display", 1)
        with self.assertRaises(ValueError):
            bench.validate_run(base, "idle", 2)
        with self.assertRaises(ValueError):
            bench.summarize(self.collect(sample(1, turns=1), workload="voice"),
                            self.collect(sample(1, turns=2), workload="voice"), None)

    def test_drops_fail_even_without_baseline_and_regressions_respect_direction(self):
        for drop in bench.DROPS:
            self.assertEqual(bench.summarize(self.collect(sample(1, **{drop: 1})), None, None), 1)
        base = self.collect(sample(1))
        for changes in ({"wake_max_us": 2200}, {"heap_largest": 57600}):
            run = self.collect(sample(1, **changes))
            self.assertEqual(bench.summarize(run, base, 10), 0)
            self.assertEqual(bench.summarize(run, base, 9), 1)
