#!/usr/bin/env python3
"""Sample OpenHomeHub counters over USB without saving serial logs. See docs/benchmark.md."""
import argparse
import json
import re
import sys
import time
from pathlib import Path


WORKLOADS = ("idle", "display", "voice", "mixed")
CONFIG = ("board", "fw", "models", "hub")
DROPS = ("mic_drops", "wake_drops", "speaker_drops")
TIMES = ("wake_max_us", "loop_max_us", "display_max_us", "first_audio_max_ms")
COUNTERS = ("mic_frames", "wake_frames", "turns") + DROPS + TIMES
MEMORY = ("heap_free", "heap_largest", "psram_free")


def request(link, command):
    link.write((command + "\n").encode())
    deadline = time.monotonic() + 3
    line = b""
    while time.monotonic() < deadline:
        line += link.read_until(size=1024)
        if line.endswith(b"\n"):
            if line.startswith(b"[bench] "):
                return line[8:].strip()
            line = b""
        elif len(line) > 1024:
            raise ValueError("Oversized USB response. Stop other serial commands.")
    raise ValueError("Missing benchmark response. Check the port and firmware.")


def snapshot(data):
    if not isinstance(data, dict) or data.keys() != set(CONFIG + COUNTERS + MEMORY + ("ms",)):
        raise ValueError("Missing or unexpected benchmark fields.")
    if (data["board"] not in ("orb", "cube", "orb-mini", "cube-mini")
            or type(data["hub"]) is not bool
            or not isinstance(data["fw"], str) or not re.fullmatch(r"[0-9]+(?:\.[0-9]+)*(?:-dev\.[0-9a-f]{7})?", data["fw"])
            or not isinstance(data["models"], str) or not re.fullmatch(r"[0-9a-fA-F]{1,64}", data["models"])):
        raise ValueError("Invalid benchmark configuration.")
    for key in COUNTERS + MEMORY + ("ms",):
        if type(data[key]) is not int or data[key] < 0:
            raise ValueError(f"Invalid measurement for {key}.")
    if data["heap_largest"] > data["heap_free"] or (not data["turns"] and data["first_audio_max_ms"]):
        raise ValueError("Inconsistent benchmark counters.")
    return data


def validate_run(run, workload, seconds):
    if not isinstance(run, dict) or run.get("workload") != workload or run.get("seconds") != seconds:
        raise ValueError("Workload or duration mismatch.")
    last = snapshot(run.get("last"))
    if abs(last["ms"] - seconds * 1000) >= 1000:
        raise ValueError("Incomplete benchmark interval.")
    if not all(last[k] for k in ("mic_frames", "wake_frames", "wake_max_us", "loop_max_us", "display_max_us")):
        raise ValueError("No complete microphone, wake and display measurements.")
    if bool(last["turns"]) != (workload in ("voice", "mixed")):
        raise ValueError("Unexpected or missing voice turns for this workload.")
    minima = run.get("min_bytes")
    for key in MEMORY:
        if not isinstance(minima, dict) or type(minima.get(key)) is not int or not 0 <= minima[key] <= last[key]:
            raise ValueError(f"Missing or invalid minimum for {key}.")
    return run


def collect(link, workload, seconds):
    link.reset_input_buffer()
    if request(link, "BENCH RESET") != b"reset":
        raise ValueError("Device did not acknowledge the benchmark reset.")
    try:
        return sample_interval(link, workload, seconds)
    finally:
        if request(link, "BENCH STOP") != b"stopped":
            raise ValueError("Device did not stop the benchmark.")


def sample_interval(link, workload, seconds):
    start = time.monotonic()
    print(f"Start {workload} now ({seconds} s).", flush=True)
    previous = None
    minima = {}
    for second in range(1, seconds + 1):
        time.sleep(max(0, start + second - time.monotonic()))
        sample = snapshot(json.loads(request(link, "BENCH?")))
        if abs(sample["ms"] - second * 1000) >= 1000:
            raise ValueError("Device reset or missed sample.")
        if previous:
            if any(sample[k] != previous[k] for k in CONFIG):
                raise ValueError("Device configuration changed during the run.")
            if sample["ms"] <= previous["ms"] or any(sample[k] < previous[k] for k in COUNTERS):
                raise ValueError("Benchmark counters stalled or reset.")
        minima = {k: min(minima.get(k, sample[k]), sample[k]) for k in MEMORY}
        previous = sample
    return validate_run(dict(workload=workload, seconds=seconds, min_bytes=minima, last=previous), workload, seconds)


def summarize(run, baseline, tolerance):
    last = run["last"]
    if baseline:
        for key in ("board", "models", "hub", "turns"):
            if last[key] != baseline["last"][key]:
                raise ValueError(f"Baseline mismatch for {key}.")
        print(f"Baseline firmware {baseline['last']['fw']}")
    print(f"{last['board']} firmware {last['fw']}, {last['ms']} ms, {last['turns']} timed replies")
    failed = False
    for key in COUNTERS + MEMORY:
        if key == "first_audio_max_ms" and not last["turns"]:
            print("first audio unmeasured")
            continue
        group = "min_bytes" if key in MEMORY else "last"
        value = run[group][key]
        label = f"{key} minimum" if key in MEMORY else key
        delta = ""
        if baseline:
            before = baseline[group][key]
            delta = f" ({value - before:+d})"
            if tolerance is not None and key in TIMES + MEMORY:
                loss = before - value if key in MEMORY else value - before
                if 100 * loss > tolerance * before:
                    delta += " regression"
                    failed = True
        if key in DROPS and value:
            failed = True
            delta += " dropped"
        print(f"{label} {value}{delta}")
    return int(failed)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True)
    parser.add_argument("--workload", choices=WORKLOADS, required=True)
    parser.add_argument("--seconds", type=int, default=60)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--max-regression", type=int, help="allowed percentage increase in times or loss of free memory")
    args = parser.parse_args(argv)
    if args.seconds <= 0:
        parser.error("--seconds must be positive")
    if args.max_regression is not None and (not args.baseline or args.max_regression < 0):
        parser.error("--max-regression requires --baseline and a nonnegative percentage")
    if args.out.exists():
        parser.error("Choose a new --out path to keep earlier measurements.")
    try:
        import serial
    except ImportError:
        parser.error("Install pyserial in your Python environment.")
    try:
        baseline = None
        if args.baseline:
            baseline = validate_run(json.loads(args.baseline.read_text()), args.workload, args.seconds)
        with serial.Serial(args.port, 115200, timeout=0.1, write_timeout=1) as link:
            run = collect(link, args.workload, args.seconds)
        result = summarize(run, baseline, args.max_regression)
        args.out.parent.mkdir(parents=True, exist_ok=True)
        with args.out.open("x") as f:
            json.dump(run, f, separators=(",", ":"))
            f.write("\n")
        return result
    except (UnicodeError, json.JSONDecodeError):
        parser.error("Malformed benchmark JSON.")
    except OSError:
        parser.error("Cannot access the USB port, baseline or output file.")
    except ValueError as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    sys.exit(main())
