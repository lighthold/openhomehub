#!/usr/bin/env python3
"""Measure how a wake-word model scores real speech from the Mac's speaker, and pick a cutoff.

WAKETEST disables triggering. WAKE? brackets each playback so a different model's peak or a delayed event
cannot score the clip. Only synthetic utterances, their PCM digests, model settings and measurements are saved.

    wake_speaker_test.py "hey orb" --port /dev/cu.usbmodemXXXX [--slot 2] [--reps 2] [--out results.json]
    wake_speaker_test.py "hey orb" --port /dev/cu.usbmodemXXXX --slot 2 --reps 2 --baseline results.json
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time
import wave

PHRASES = {
    "okay nabu": {
        "wake": ["Okay Nabu", "Okay, Nabu", "OK Nabu!"],
        "other": ["okay now", "okay neighbour", "okay number", "okay navy", "okay noodle", "okay new",
                  "okay rabbit", "okay maybe", "okay thank you", "okay", "Nabu", "hey Google", "hey Siri",
                  "hey Alexa", "good morning", "what's the weather", "turn the lights on", "set a timer"],
    },
    "hey orb": {
        "wake": ["hey Orb", "hey, Orb", "Hey Orb!"],
        "other": ["hey Bob", "hey Rob", "hey Ord", "hey or", "hey Orv", "hey all", "hey door", "hey, are we",
                  "okay Orb", "orbit", "hey Siri", "hey Google", "hey Alexa", "hey honey", "hey, good morning",
                  "what's the weather", "hey Orla", "hey Gord", "hey, Herb", "hey robe"],
    },
    "hey charlie": {
        "wake": ["hey Charlie", "hey, Charlie", "Hey Charlie!"],
        "other": ["hey harley", "hey marley", "hey barley", "hey Charles", "hey Charlotte", "hey Carly", "hey chili",
                  "hey Charlene", "hey sharpie", "okay Charlie Brown", "Charlie", "hey Siri", "hey Google",
                  "hey honey", "hey darling", "hey Molly", "hey Arlie", "what's the weather", "hey, good morning"],
    },
}
PREFERRED_VOICES = ["Samantha", "Alex", "Fred", "Victoria", "Daniel", "Karen", "Tom"]
RATES = (150, 185)                  # words per minute
LISTEN_S = 1.8                      # how long to collect peaks after an utterance
MODEL = re.compile(rb"\[wake\] slot (\d+) ([0-9a-f]{16}) .+? (not )?loaded")
SCORE = re.compile(rb"\[wake\] slot (\d+) .* raw (\d+)/(\d+) cutoff (\d+) runs (\d+)")
FOOTER = re.compile(rb"\[wake\] (\d+) models, .* board ([a-z0-9-]+)")


def installed_voices():
    listing = subprocess.run(["say", "-v", "?"], capture_output=True, text=True, check=True).stdout
    names = {line.split()[0] for line in listing.splitlines() if line.strip()}
    return [v for v in PREFERRED_VOICES if v in names] or [None]


def reply(link, command):
    link.write(command.encode() + b"\n")
    deadline = time.monotonic() + 5
    line = b""
    while time.monotonic() < deadline:
        line += link.readline()
        if line.endswith(b"\n"):
            yield line.strip()
            line = b""
    raise TimeoutError(f"No complete response to {command}. Check the port and firmware version.")


def test_mode(link, on):
    for line in reply(link, "WAKETEST ON" if on else "WAKETEST OFF"):
        if line == (b"[wake] test mode 1" if on else b"[wake] test mode 0"):
            return


def snapshot(link):
    models, scores = {}, {}
    for line in reply(link, "WAKE?"):
        if m := MODEL.fullmatch(line):
            if not m[3]:
                models[int(m[1])] = m[2].decode()
        elif m := SCORE.fullmatch(line):
            slot, peak, scale, cutoff, runs = map(int, m.groups())
            if not scale or scale % 255 or peak > scale or cutoff > 255:
                raise ValueError("Invalid wake score")
            scores[slot] = (peak, scale, cutoff, runs)
        elif m := FOOTER.fullmatch(line):
            # The stop detector has scores but no entry in the wake-word inventory.
            if len(models) != int(m[1]) or not models.keys() <= scores.keys():
                raise ValueError("Incomplete wake model inventory or scores")
            config = {str(s): {"id": mid, "cutoff": scores[s][2], "window": scores[s][1] // 255}
                      for s, mid in models.items()}
            return {"board": m[2].decode(), "models": config}, scores


def pcm_digest(path):
    with wave.open(str(path)) as wav:
        pcm = wav.readframes(wav.getnframes())
        if wav.getparams()[:3] != (1, 2, 16000) or len(pcm) != 2 * wav.getnframes() or not any(pcm):
            raise ValueError("Missing or invalid synthesized audio")
    return hashlib.sha256(pcm).hexdigest()


def clip(folder, output, baseline, previous, index, item):
    if baseline:
        old = previous[index] if index < len(previous) else {}
        if not isinstance(old, dict) or any(old.get(k) != v for k, v in item.items()):
            raise ValueError(f"Baseline clip {index + 1} differs")
        digest = old.get("sha256")
        if not isinstance(digest, str) or not re.fullmatch("[a-f0-9]{64}", digest):
            raise ValueError(f"Baseline clip {index + 1} differs")
        path = baseline.parent / "wake-clips" / (digest + ".wav")
        if pcm_digest(path) != digest:
            raise ValueError(f"Baseline clip {index + 1} differs")
    else:
        path = Path(folder) / "clip.wav"
        voice = item["voice"]
        args = ["say", "-r", str(item["rate"])] + (["-v", voice] if voice else [])
        subprocess.run(args + ["-o", str(path), "--file-format=WAVE", "--data-format=LEI16@16000", item["text"]], check=True)
        digest = pcm_digest(path)
    saved = output.parent / "wake-clips" / (digest + ".wav")
    saved.parent.mkdir(parents=True, exist_ok=True)
    if not saved.exists():
        shutil.copyfile(path, saved)
    elif pcm_digest(saved) != digest:
        raise ValueError("Saved clip does not match its digest")
    return saved, digest


def measure(link, path, config, slot):
    before, _ = snapshot(link)
    if before != config:
        raise ValueError("Wake models or settings changed before playback")
    subprocess.run(["afplay", str(path)], check=True)
    time.sleep(LISTEN_S)
    after, scores = snapshot(link)
    if after != config or not scores[slot][3]:
        raise ValueError("Wake models changed or the selected model did not run during playback")
    peak, scale, _, runs = scores[slot]
    return {"peak": peak / scale, "runs": runs}


def summary(rows):
    wake = sorted(r["peak"] for r in rows if r["kind"] == "wake")
    other = sorted(r["peak"] for r in rows if r["kind"] == "other")
    print(f"\nwake phrase: {len(wake)} utterances, lowest {wake[0]:.3f}, median {wake[len(wake) // 2]:.3f}")
    print(f"other phrases: {len(other)} utterances, highest {other[-1]:.3f}")
    loudest = sorted((r for r in rows if r["kind"] == "other"), key=lambda r: r["peak"], reverse=True)[:5]
    print("closest other phrases:", ", ".join(f"{r['text']!r} ({r['voice']}) {r['peak']:.3f}" for r in loudest))
    for cutoff in (0.6, 0.7, 0.8, 0.85, 0.9, 0.95):
        misses = sum(p < cutoff for p in wake)
        false_wakes = sum(p >= cutoff for p in other)
        print(f"cutoff {cutoff:.2f}: {misses}/{len(wake)} missed, {false_wakes}/{len(other)} false wakes")


def compare(report, baseline):
    if not isinstance(baseline, dict) or baseline.get("config") != report["config"] or baseline.get("slot") != report["slot"]:
        raise ValueError("Baseline board, model, slot or settings differ")
    previous = baseline.get("rows")
    if not isinstance(previous, list) or len(previous) != len(report["rows"]):
        raise ValueError("Baseline sample count differs")
    cutoff = report["config"]["models"][str(report["slot"])]["cutoff"] / 255
    regressions = 0
    for i, (old, new) in enumerate(zip(previous, report["rows"]), 1):
        if not isinstance(old, dict) or any(old.get(k) != new[k] for k in ("kind", "text", "voice", "rate", "sha256")):
            raise ValueError(f"Baseline clip {i} differs")
        peak = old.get("peak")
        if type(peak) not in (int, float) or not 0 <= peak <= 1 or type(old.get("runs")) is not int or old["runs"] <= 0:
            raise ValueError(f"Invalid baseline score for clip {i}")
        wanted = new["kind"] == "wake"
        if (peak >= cutoff) == wanted and (new["peak"] >= cutoff) != wanted:
            print(f"clip {i} regressed to a {'miss' if wanted else 'false wake'}")
            regressions += 1
    print(f"{regressions} newly incorrect decisions at cutoff {cutoff:.4f}")
    return regressions


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("word", choices=sorted(PHRASES))
    parser.add_argument("--port", required=True, help="the device's USB serial port")
    parser.add_argument("--slot", type=int, help="loaded wake-word slot from WAKE? (required if several)")
    parser.add_argument("--reps", type=int, default=1, help="playbacks per phrase, voice and rate")
    parser.add_argument("--out", type=Path, help="JSON file for the results")
    parser.add_argument("--baseline", type=Path, help="fail on newly missed wakes or false wakes on matching clips")
    args = parser.parse_args()
    if args.reps < 1:
        parser.error("--reps must be positive")
    suffix = "_current" if args.baseline else ""
    out = args.out or Path("out") / f"wake_test_{args.word.replace(' ', '_')}{suffix}.json"
    if args.baseline and args.baseline.resolve() == out.resolve():
        parser.error("Choose an output separate from the baseline")
    baseline = json.loads(args.baseline.read_text()) if args.baseline else None

    previous = baseline.get("rows") if isinstance(baseline, dict) else None
    if args.baseline and not isinstance(previous, list):
        parser.error("Invalid speaker baseline")

    import serial  # pyserial
    if args.baseline:
        if any(not isinstance(r, dict) or r.get("voice") not in [None, *PREFERRED_VOICES] for r in previous):
            parser.error("Invalid baseline voice")
        voices = list(dict.fromkeys(r.get("voice") for r in previous))
    else:
        voices = installed_voices()
    items = [{"kind": kind, "text": text, "voice": voice, "rate": rate}
             for kind, phrases in PHRASES[args.word].items() for text in phrases for voice in voices for rate in RATES]
    if args.baseline and (not items or len(previous) != len(items) * args.reps):
        parser.error("Baseline sample count differs")
    rows = []
    with serial.Serial(args.port, 115200, timeout=0.1, write_timeout=1) as link, tempfile.TemporaryDirectory() as folder:
        link.reset_input_buffer()
        config, _ = snapshot(link)
        loaded = list(map(int, config["models"]))
        slot = args.slot if args.slot is not None else (loaded[0] if len(loaded) == 1 else None)
        if slot not in loaded:
            parser.error(f"Select a loaded wake model with --slot. Loaded slots {loaded}")
        print(f"Testing {config['board']} slot {slot}")
        if args.baseline and (baseline.get("slot") != slot or baseline.get("config") != config):
            parser.error("Baseline board, model, slot or settings differ")
        try:
            test_mode(link, True)
            for item in items:
                path, digest = clip(folder, out, args.baseline, previous, len(rows), item)
                for _ in range(args.reps):
                    score = measure(link, path, config, slot)
                    rows.append({**item, "sha256": digest, **score})
                    print(f"{item['kind']:5} {score['peak']:.3f}  {item['text']!r:28} {item['voice']} {item['rate']}", flush=True)
        finally:
            test_mode(link, False)
    summary(rows)
    report = {"slot": slot, "config": config, "rows": rows}
    out.write_text(json.dumps(report, indent=1) + "\n")
    print("raw results in", out)
    if args.baseline and compare(report, baseline):
        raise SystemExit(1)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, wave.Error, EOFError, subprocess.CalledProcessError, ImportError) as error:
        raise SystemExit(str(error)) from error
