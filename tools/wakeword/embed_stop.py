#!/usr/bin/env python3
"""Writes the firmware's stop-word header (firmware/openhomehub/stop_model.h) from a model train.sh made.

    python3 tools/wakeword/embed_stop.py <out>/model.tflite <out>/model.json > firmware/openhomehub/stop_model.h

The stop word is the firmware's own model, not a bot's: it is built into the image of the boards with echo cancelling
and runs only while the device speaks or an alarm rings (wake_tflm.cpp kStopSlot). The header holds the model as a byte
array and the operating point train.py chose for it (cutoff and sliding window, model.json "micro"). Standard library
only, so it runs without the trainer's environment.
"""
import json
import sys
from pathlib import Path


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    model, meta = Path(sys.argv[1]).read_bytes(), json.loads(Path(sys.argv[2]).read_text())
    if model[4:8] != b"TFL3" or not 1000 <= len(model) <= 96 * 1024:
        print("not a microWakeWord model of 1 to 96 KB", file=sys.stderr)
        return 1
    micro, q = meta.get("micro", {}), meta.get("quality", {})
    if micro.get("feature_step_size", 10) != 10:
        print("the firmware takes models with a 10 ms feature step only", file=sys.stderr)
        return 1
    cutoff = round(min(1.0, max(0.0, float(micro.get("probability_cutoff", 0.97)))) * 255)
    window = max(1, min(20, round(micro.get("sliding_window_size", 5))))
    arena = max(0, round(micro.get("tensor_arena_size", 0)))
    out = [
        "#pragma once",
        "// The stop word (\"Stopp\"/\"stop\"), trained with tools/wakeword/train.sh and written by tools/wakeword/embed_stop.py;",
        "// do not edit by hand. Licence and training data: NOTICE (\"Stop-word model\").",
        f"// Model SHA-256 {meta.get('sha256', '?')[:16]}...; measured on held-out clips (model.json \"quality\"): recall",
        f"// {q.get('recall', '?')}, in noise {q.get('recall_noisy', '?')}, Mac voices {q.get('recall_mac', '?')}, "
        f"{q.get('fa_per_hour', '?')} false accepts per hour of speech, near misses {q.get('near_miss_accepts', '?')}.",
        "#include <stdint.h>",
        f"static constexpr uint8_t kStopCutoff = {cutoff};      // probability_cutoff {micro.get('probability_cutoff')}",
        f"static constexpr uint8_t kStopWindow = {window};",
        f"static constexpr uint32_t kStopArena = {arena};",
        "alignas(16) static const uint8_t kStopModel[] = {",
    ]
    for i in range(0, len(model), 20):
        out.append("  " + ", ".join(f"0x{b:02x}" for b in model[i:i + 20]) + ",")
    out.append("};")
    print("\n".join(out))
    return 0


if __name__ == "__main__":
    sys.exit(main())
