"""Drive the speaker test with simulated USB replies and synthetic PCM, without opening a microphone or serial port."""
from collections import deque
from contextlib import redirect_stderr, redirect_stdout
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import types
import unittest
from unittest.mock import patch
import wave

if __package__:
    from . import wake_speaker_test as speaker
else:
    import wake_speaker_test as speaker


class Port:
    def __init__(self, models=2):
        self.models = models
        self.commands = []
        self.pending = deque()
        self.scores = iter([0, 0, 800, 0, 799])
        self.runs = 30

    def reset_input_buffer(self):
        self.pending.clear()

    def write(self, data):
        command = data.decode().strip()
        self.commands.append(command)
        if command == "WAKE?":
            lines = ["[wake] slot 2 1234567812345678 private loaded",
                     "[wake] slot 3 2222222222222222 unavailable not loaded",
                     "[wake] slot 16 last 1.00 peak 1.00 cutoff 0.90 invoke 42 us raw 1275/1275 cutoff 230 runs 30",
                     "[wake] slot 7 event peak 1.000",
                     f"[wake] slot 2 last 0.00 peak 0.63 cutoff 0.63 invoke 42 us raw {next(self.scores)}/1275 cutoff 160 runs {self.runs}"]
            if self.models == 2:
                lines += ["[wake] slot 7 3333333333333333 other loaded",
                          "[wake] slot 7 last 1.00 peak 1.00 cutoff 0.90 invoke 42 us raw 1275/1275 cutoff 230 runs 30"]
            lines.append(f"[wake] {self.models} models, PSRAM free 400000, echo guard 700 ms then 50 % of the way to 1.0 (ECHOGUARD) board orb")
        else:
            lines = ["[wake] test mode " + {"WAKETEST ON": "1", "WAKETEST OFF": "0"}[command]]
        self.pending.extend((line + "\r\n").encode() for line in lines)

    def readline(self):
        return self.pending.popleft()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        pass


def speech(command, *, check, **kwargs):
    if not check:
        raise AssertionError("an audio failure would go unnoticed")
    if command[0] == "afplay":
        return
    if "-o" not in command:
        return types.SimpleNamespace(stdout="Alex en_US")
    with wave.open(command[command.index("-o") + 1], "wb") as file:
        file.setparams((1, 2, 16000, 0, "NONE", "not compressed"))
        file.writeframes(b"\x01\x00" * 160)


class SpeakerTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.out = Path(folder.name) / "current.json"

    def run_tool(self, port, *args, audio=speech):
        argv = ["speaker", "hey orb", "--port", "fake", "--out", str(self.out), *args]
        serial = types.SimpleNamespace(Serial=lambda *a, **kw: port)
        with patch.object(sys, "argv", argv), patch.dict(sys.modules, serial=serial), \
                patch.object(speaker, "PHRASES", {"hey orb": {"wake": ["hey Orb"], "other": ["hey Rob"]}}), \
                patch.object(speaker, "RATES", [150]), patch.object(speaker.time, "sleep"), \
                patch.object(subprocess, "run", side_effect=audio), redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()):
            speaker.main()
        raw = self.out.read_text()
        self.assertNotIn("private", raw)
        return json.loads(raw)

    def test_selects_only_loaded_model_and_excludes_stop_and_neighbours(self):
        for port, args in [(Port(1), ()), (Port(), ("--slot", "2"))]:
            result = self.run_tool(port, *args)
            self.assertEqual(result["slot"], 2)
            self.assertEqual([r["peak"] for r in result["rows"]], [800 / 1275, 799 / 1275])
            self.assertEqual(port.commands[-1], "WAKETEST OFF")

    def test_ambiguous_unloaded_and_stop_slots_are_refused(self):
        for args in [(), ("--slot", "3"), ("--slot", "16")]:
            port = Port()
            with self.assertRaises(SystemExit):
                self.run_tool(port, *args)
            self.assertEqual(port.commands, ["WAKE?"])

    def test_baseline_tracks_individual_decisions_at_the_exact_threshold(self):
        baseline = self.out.with_name("before.json")
        self.run_tool(Port(1))
        self.out.rename(baseline)
        self.run_tool(Port(1), "--baseline", str(baseline))
        for scores in [(799, 799), (800, 800)]:
            port = Port(1)
            port.scores = iter([0, 0, scores[0], 0, scores[1]])
            with self.assertRaises(SystemExit) as failure:
                self.run_tool(port, "--baseline", str(baseline))
            self.assertEqual(failure.exception.code, 1)
        reference = json.loads(baseline.read_text())
        reference["rows"][0]["sha256"] = "different"
        baseline.write_text(json.dumps(reference))
        with self.assertRaisesRegex(ValueError, "clip 1 differs"):
            self.run_tool(Port(1), "--baseline", str(baseline))

    def test_replays_saved_pcm_and_rejects_a_modified_clip(self):
        def replay(command, **kwargs):
            self.assertNotIn("-o", command)
            return speech(command, **kwargs)
        report = self.run_tool(Port(1))
        baseline = self.out.with_name("before.json")
        self.out.rename(baseline)
        self.run_tool(Port(1), "--baseline", str(baseline), audio=replay)
        path = self.out.parent / "wake-clips" / (report["rows"][0]["sha256"] + ".wav")
        with wave.open(str(path), "wb") as file:
            file.setparams((1, 2, 16000, 0, "NONE", "not compressed"))
            file.writeframes(b"\x02\x00" * 160)
        with self.assertRaisesRegex(ValueError, "clip 1 differs"):
            self.run_tool(Port(1), "--baseline", str(baseline), audio=replay)

    def test_failed_audio_and_incomplete_inference_leave_tuning_mode(self):
        def fail(command, **kwargs):
            if "-o" in command:
                raise subprocess.CalledProcessError(1, "say")
            return speech(command, **kwargs)
        for audio, error in [(fail, subprocess.CalledProcessError), (speech, ValueError)]:
            port = Port(1)
            port.runs = 0
            with self.assertRaises(error):
                self.run_tool(port, audio=audio)
            self.assertEqual(port.commands[-1], "WAKETEST OFF")
            self.assertFalse(self.out.exists())


if __name__ == "__main__":
    unittest.main()
