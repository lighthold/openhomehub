# qwend: the relay's persistent Qwen3-TTS helper (src/qwen.ts). It keeps one Qwen3-TTS model loaded on the GPU with
# MLX (mlx-audio, https://github.com/Blaizzy/mlx-audio, MIT) and streams each sentence back while it is still being
# generated: the first 0.32 s of audio leaves after about 0.15 s, the rest follows faster than real time.
#
# Installed by scripts/install.sh into <data dir>/qwen/venv (pinned, hash-checked requirements.txt) with the model in
# <data dir>/qwen/models/<name> (pinned revision, SHA-256 per file, src/qwenmodels.ts). Runs offline: it never
# downloads anything (HF_HUB_OFFLINE), and the relay starts it with the model directory.
#
#   qwend.py --model <dir> [--interval 0.32] [--clone-audio <wav> [--clone-text <transcript>]]
#
# stdin: one JSON object per line.
#   {"id": 1, "text": "...", "lang": "de", "speaker": "ryan", "instruct": ""}   a sentence (lang "de" or "en")
#   {"cancel": 1}                                                                stop that sentence (a tap)
# stdout: binary frames, little-endian: uint32 id, int32 n, then n bytes of PCM16 LE mono 24 kHz (the speechd format).
#   n = 0 ends a sentence, n = -1 means it failed. Id 0 with n = 0 is sent once when the model is loaded and warm.
# Sentences run one at a time, in order. Nothing is written to disk and nothing is logged (stderr gets errors only,
# never the text).
import argparse
import json
import os
import struct
import sys
import threading
import queue

os.environ.setdefault("HF_HUB_OFFLINE", "1")
os.environ.setdefault("TRANSFORMERS_OFFLINE", "1")
os.environ.setdefault("TOKENIZERS_PARALLELISM", "false")

import numpy as np  # noqa: E402

LANGS = {"de": "german", "en": "english"}
# The frames get the real stdout to themselves; anything a library prints goes to stderr instead.
out = os.fdopen(os.dup(1), "wb")
os.dup2(2, 1)
sys.stdout = sys.stderr
out_lock = threading.Lock()


def frame(job_id: int, n: int, data: bytes = b"") -> None:
    with out_lock:
        out.write(struct.pack("<Ii", job_id, n) + data)
        out.flush()


def pcm16(audio) -> bytes:
    a = np.asarray(audio, dtype=np.float32).reshape(-1)
    return (np.clip(a, -1.0, 1.0) * 32767.0).astype("<i2").tobytes()


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--model", required=True)
    ap.add_argument("--interval", type=float, default=0.32)
    ap.add_argument("--clone-audio", default="")
    ap.add_argument("--clone-text", default="")
    a = ap.parse_args()

    from mlx_audio.tts.utils import load_model

    model = load_model(a.model)
    kind = getattr(model.config, "tts_model_type", "base")
    clone = bool(a.clone_audio)
    if clone and kind != "base":
        sys.exit("voice cloning needs a Base model")
    if not clone and kind != "custom_voice":
        sys.exit("preset speakers need a CustomVoice model")
    speakers = set(model.get_supported_speakers() or [])

    jobs: "queue.Queue[dict | None]" = queue.Queue()
    cancelled: set[int] = set()

    def read() -> None:
        for line in sys.stdin:
            try:
                msg = json.loads(line)
            except ValueError:
                continue
            if "cancel" in msg:
                cancelled.add(int(msg["cancel"]))
            elif "id" in msg:
                jobs.put(msg)
        jobs.put(None)

    def speak(job: dict, emit) -> None:
        text = str(job.get("text", "")).strip()
        lang = LANGS.get(job.get("lang", ""), "auto")
        kw = dict(text=text, lang_code=lang, stream=True, streaming_interval=a.interval,
                  max_tokens=60 + 3 * len(text))       # about 1.3 tokens per character; a runaway sentence stops
        if clone:
            kw.update(ref_audio=a.clone_audio, ref_text=a.clone_text or None)
        else:
            sp = str(job.get("speaker", "")).lower()
            if sp not in speakers:
                raise ValueError("unknown speaker")
            kw["voice"] = sp
            if job.get("instruct"):
                kw["instruct"] = str(job["instruct"])
        for r in model.generate(**kw):
            if emit(r.audio) is False:
                return

    # Warm up both languages (the first generation compiles the GPU kernels, about 3 s), then say we are ready.
    warm_speaker = next(iter(sorted(speakers)), "")
    for text, lang in (("Hallo.", "de"), ("Hello.", "en")):
        speak({"text": text, "lang": lang, "speaker": warm_speaker}, lambda _a: None)
    frame(0, 0)

    threading.Thread(target=read, daemon=True).start()
    while True:
        job = jobs.get()
        if job is None:
            return
        jid = int(job["id"])
        if jid in cancelled:
            cancelled.discard(jid)
            frame(jid, 0)
            continue

        def emit(audio, jid=jid):
            if jid in cancelled:
                return False
            b = pcm16(audio)
            if b:
                frame(jid, len(b), b)
            return True

        try:
            speak(job, emit)
            frame(jid, 0)
        except Exception as e:  # noqa: BLE001 - any failure ends this sentence only
            print(f"qwend: sentence failed: {type(e).__name__}", file=sys.stderr, flush=True)
            frame(jid, -1)
        cancelled.discard(jid)


if __name__ == "__main__":
    main()
