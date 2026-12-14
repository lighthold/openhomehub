# Measure a device over USB

Use a paired Orb, Cube or mini with the default microWakeWord engine. Start with the device idle,
a loaded wake word, and the USB console closed. Install `pyserial` in your Python environment.
Keep the board, power supply, room, volume, models and Thread setup the same between runs.
The tools run locally. Neither tool saves the console stream or microphone audio.

## Audio, display and memory

Run from the repository root. Start the activity when the tool prints the start message.
Use a fresh output filename for each run.

```sh
python3 tools/device_bench.py --port /dev/cu.usbmodemXXXX --workload idle --out out/idle.json
python3 tools/device_bench.py --port /dev/cu.usbmodemXXXX --workload idle --out out/after.json \
  --baseline out/idle.json --max-regression 10
```

Each run defaults to 60 seconds. Use `--seconds` for a different duration. The workload is a label
for the activity you perform. The tool sends only `BENCH RESET`, `BENCH?` once a second and
`BENCH STOP`. If USB disconnects mid-run, send `BENCH STOP` or restart the device.

| Workload | Repeat the same activity on both builds |
| --- | --- |
| `idle` | Leave the clock visible without talking or touching the device. |
| `display` | Swipe through the same screens in the same order and at the same pace. |
| `voice` | Ask the same short questions at fixed times. Wait for each reply to finish. |
| `mixed` | Repeat the voice run with the same screen interactions between turns. |

The JSON contains elapsed milliseconds, firmware, board, a checksum of loaded models and live
detector settings, and whether the Thread border router was started. Check attachment separately
with `THREAD STATUS`. The timing and loss counters cover the whole interval.

| Field | Meaning |
| --- | --- |
| `mic_frames`, `mic_drops` | Mono blocks produced, and failed sends to the relay audio queue including pre-roll. |
| `wake_frames`, `wake_drops` | Feature rows processed, and individual PCM samples lost at the wake engine input. |
| `speaker_drops` | Blocks rejected by the speech playback queue. |
| `wake_max_us` | Longest time to run one feature row across the active detectors. |
| `loop_max_us`, `display_max_us` | Longest main loop excluding the console and final sleep, and longest UI loop call. These measure CPU-side work, not panel refresh. |
| `turns`, `first_audio_max_ms` | Count and longest interval from the relay's thinking state to the first accepted reply PCM while speaking. This includes relay and network time and excludes speaker buffering. |
| `heap_free`, `heap_largest`, `psram_free` | Free internal byte-addressable memory, its largest block, and free PSRAM in bytes. `min_bytes` holds the lowest observed sample of each. Brief dips between polls can be missed. |

The tool rejects incomplete samples, changed settings and mismatched workloads or reply counts.
Dropped audio fails the run. With a baseline, the tool prints differences. The optional
`--max-regression` percentage sets the allowed rise in peak times and fall in memory minima.
The example uses 10 percent. Repeat a surprising result to check for network or room variation.

## Test a single wake word

On macOS, use `WAKE?` to find the loaded slot for the phrase. The installed default is
“Okay Nabu”. The fixtures also cover “hey orb” and “hey charlie” for matching trained models.
Specify `--slot` when more than one model is loaded.

```sh
python3 tools/wake_speaker_test.py "okay nabu" --port /dev/cu.usbmodemXXXX --out out/before.json
python3 tools/wake_speaker_test.py "okay nabu" --port /dev/cu.usbmodemXXXX \
  --baseline out/before.json --out out/current.json
```

Reports default to the git-ignored `out/` directory. Keep the Mac speaker position and volume fixed. The tool enables `WAKETEST ON` to suppress
triggers, clears the score window before each synthetic clip and reads the selected detector's
peak and inference count afterwards. It restores normal detection on exit. After a lost connection
send `WAKETEST OFF`. The JSON contains synthetic phrases, voice and rate, PCM digests, model IDs,
settings and scores. Keep the adjacent `wake-clips/` directory with the JSON file. It holds
the synthetic WAV files so each comparison can verify and replay the exact same audio.
A comparison requires the same board, slots, detector settings and clips.
It fails on each newly missed wake or newly accepted distractor at the device's actual cutoff.
These are quiet-room detector decisions. Test real speakers and playback echo separately.
