#!/usr/bin/env python3
"""Measure how a wake-word model scores real speech from the Mac's speaker, and pick a cutoff.

The device is switched to WAKETEST, where the engine never fires and instead prints, for every utterance, the highest
smoothed score it reached ("[wake] slot N event peak 0.873"). This script speaks the wake phrase and a set of
similar-sounding phrases with several macOS voices at two speaking rates, collects the peak for each, and prints how
many misses and false wakes each candidate cutoff would give. Set the result with the serial command CUTOFF.

    wake_speaker_test.py "hey orb" --port /dev/cu.usbmodemXXXX [--reps 2] [--out results.json]
"""
import argparse
import json
import re
import subprocess
import time

import serial  # pyserial

PHRASES = {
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
PEAK = re.compile(rb"\[wake\] .*event peak ([0-9.]+)")


def installed_voices():
    listing = subprocess.run(["say", "-v", "?"], capture_output=True, text=True).stdout
    names = {line.split()[0] for line in listing.splitlines() if line.strip()}
    chosen = [v for v in PREFERRED_VOICES if v in names]
    return chosen or [None]         # None: the system voice


class Device:
    def __init__(self, port):
        self.link = serial.Serial(port, 115200, timeout=0.1)

    def command(self, text):
        self.link.write(text.encode() + b"\n")

    def peak_after(self, speak):
        """Runs speak(), then returns the highest peak the device reports within LISTEN_S (0.0 if none)."""
        self.link.reset_input_buffer()
        speak()
        deadline, pending, best = time.time() + LISTEN_S, b"", 0.0
        while time.time() < deadline:
            pending += self.link.read(4096)
            lines = pending.split(b"\n")
            pending = lines.pop()
            for line in lines:
                hit = PEAK.search(line)
                if hit:
                    best = max(best, float(hit.group(1)))
        return best


def say(text, voice, rate):
    args = ["say", "-r", str(rate)] + (["-v", voice] if voice else []) + [text]
    return lambda: subprocess.run(args, check=False)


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


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("word", choices=sorted(PHRASES))
    parser.add_argument("--port", required=True, help="the device's USB serial port")
    parser.add_argument("--reps", type=int, default=1, help="utterances per phrase, voice and rate")
    parser.add_argument("--out", help="JSON file for the raw results (default wake_test_<word>.json)")
    args = parser.parse_args()

    device = Device(args.port)
    device.command("WAKETEST ON")
    time.sleep(0.5)
    rows = []
    try:
        for kind in ("wake", "other"):
            for text in PHRASES[args.word][kind]:
                for voice in installed_voices():
                    for rate in RATES:
                        for _ in range(args.reps):
                            peak = device.peak_after(say(text, voice, rate))
                            rows.append({"kind": kind, "text": text, "voice": voice, "rate": rate, "peak": peak})
                            print(f"{kind:5} {peak:.3f}  {text!r:28} {voice} {rate}", flush=True)
    finally:
        device.command("WAKETEST OFF")
    summary(rows)
    out = args.out or f"wake_test_{args.word.replace(' ', '_')}.json"
    with open(out, "w") as f:
        json.dump(rows, f, indent=1)
    print("raw results in", out)


if __name__ == "__main__":
    main()
