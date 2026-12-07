"""Trains one microWakeWord model for a spoken name, headless, on the Mac. train.sh sets up the environment and runs this.

    train.py --home <dir> --name Kira --lang de --out <dir> [--ipa "kˈiːʁa"] [--quick]

<home> (the relay's <data>/wakeword) keeps everything that can be reused between names: the Python environment, the
voices, the downloaded negative speech and its features. A run writes into <home>/runs/<slug>/ and, when it is done,
puts model.tflite and model.json into --out. Nothing here goes into git.

What a model learns from, all of it permissively licensed (tools/wakeword/README.md has the recipe and its numbers):
  positives    the name spoken by synthetic voices (synth.py), each in its own language's phonemes: the German Piper
               voices Thorsten and Thorsten emotional (CC0), the LibriTTS-R generator (904 English speakers mixed in
               pairs, CC BY 4.0) and VCTK (109 British speakers, CC BY 4.0), at varied speed and pitch, in generated
               rooms (image method), noise, music and babble, through a random microphone response; and, with
               --personal, the household's own recordings of real wakes
  negatives    sounds close to the name that are not the name (near_misses), random sentences in German and English
               from the same voices, real read speech (Multilingual LibriSpeech German and LibriSpeech English, both
               CC BY 4.0), noise and music; with --personal, recorded near misses
Held out for the numbers in model.json: speakers and a whole voice (Kerstin) no training hears, the Mac's own voices,
and 10 hours of other real speech for false accepts per hour; validation uses yet other speakers and speech.
The training itself is microWakeWord (OHF-Voice/micro-wake-word, Apache-2.0), its MixedNet in the size of the
published okay_nabu model, converted to a quantised streaming TFLite model.
"""
from __future__ import annotations

import argparse
import hashlib
import io
import json
import math
import os
import random
import re
import shutil
import subprocess
import sys
import tarfile
import time
import unicodedata
import urllib.request
import wave
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import synth  # noqa: E402

RATE = 16000
# Real speech for the negatives: (url, sha256 or "", what it is). Downloaded once into <home>/downloads.
LIBRISPEECH = {"train": ["https://www.openslr.org/resources/12/dev-clean.tar.gz", "https://www.openslr.org/resources/12/dev-other.tar.gz"],
               "test": ["https://www.openslr.org/resources/12/test-clean.tar.gz"]}
MLS_DE = {"train": "https://huggingface.co/api/datasets/facebook/multilingual_librispeech/parquet/german/dev/0.parquet",
          "test": "https://huggingface.co/api/datasets/facebook/multilingual_librispeech/parquet/german/test/0.parquet"}
# Voices: file name -> url. The .json beside each .onnx/.pt is fetched too.
# Piper voices at a pinned revision of rhasspy/piper-voices; the licence of each voice's data is in its MODEL_CARD.
HF = "https://huggingface.co/rhasspy/piper-voices/resolve/b9110752e0ab85cfcf6fc4606b9a08df4c5c1c25"
VOICES = {
    "de_DE-thorsten-medium.onnx": f"{HF}/de/de_DE/thorsten/medium/de_DE-thorsten-medium.onnx",                       # CC0
    "de_DE-thorsten_emotional-medium.onnx": f"{HF}/de/de_DE/thorsten_emotional/medium/de_DE-thorsten_emotional-medium.onnx",  # CC0
    "de_DE-kerstin-medium.onnx": f"{HF}/de/de_DE/kerstin/medium/de_DE-kerstin-medium.onnx",                         # CC0
    # Not used: de_DE-mls-medium (236 speakers) and the M-AILABS voices (karlsson, eva_k, ramona) say a short name as
    # babble ("Yeah", "Pia", 1-3 s of sound for "Kira"); measured with Hex's speech recognition, 2026-12-07.
    "en_GB-vctk-medium.onnx": f"{HF}/en/en_GB/vctk/medium/en_GB-vctk-medium.onnx",       # 109 speakers, VCTK, CC BY 4.0
    "en_US-libritts_r-medium.pt": "https://github.com/rhasspy/piper-sample-generator/releases/download/v2.0.0/en_US-libritts_r-medium.pt",
}
GENERATOR_JSON = "https://raw.githubusercontent.com/rhasspy/piper-sample-generator/2971426a55072f7d22fec416ca7800df8bd23207/models/en_US-libritts_r-medium.pt.json"

T0 = time.time()


def say(msg: str, **kv):
    """Progress for the relay: one JSON line per step on stdout."""
    print(json.dumps({"t": round(time.time() - T0, 1), "step": msg, **kv}), flush=True)


def fetch(url: str, dest: Path):
    if dest.exists():
        return dest
    dest.parent.mkdir(parents=True, exist_ok=True)
    tmp = dest.with_suffix(dest.suffix + ".part")
    req = urllib.request.Request(url, headers={"User-Agent": "openhomehub-wakeword/1"})
    with urllib.request.urlopen(req, timeout=120) as r, open(tmp, "wb") as f:
        shutil.copyfileobj(r, f, 1 << 20)
    tmp.rename(dest)
    return dest


def wav_write(path: Path, a: np.ndarray):
    pcm = np.clip(a * 32767 if a.dtype.kind == "f" else a, -32768, 32767).astype(np.int16)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE); w.writeframes(pcm.tobytes())


def wav_read(path: Path) -> np.ndarray:
    with wave.open(str(path), "rb") as w:
        return np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(np.float32) / 32768


def chunks(a: np.ndarray, seconds: float = 10.0):
    n = int(seconds * RATE)
    for i in range(0, len(a), n):
        c = a[i:i + n]
        if len(c) > RATE:
            yield c


# ---------------------------------------------------------------------------------------------------------------
# Shared data: once per <home>
# ---------------------------------------------------------------------------------------------------------------
PROFILE = "full"   # "quick" (--quick) or "full": the shared negative data of each lives in its own folder
DATA_VERSION = 3   # raised when the shared speech changes; older folders are deleted
AUG_VERSION = 6    # raised when the noise, rooms or features change (their folders end in -a<n>)


def data_dir(home: Path) -> Path:
    """The shared negative data (real speech, noise, sentences and their features) of this run's profile."""
    return home / "data" / f"{PROFILE}-v{DATA_VERSION}"


def aug_dir(home: Path, what: str) -> Path:
    """background, rir or features of the current augmentation version."""
    return data_dir(home) / f"{what}-a{AUG_VERSION}"


def drop_old_data(home: Path):
    """Shared data of an older trainer version (up to 2.5 GB): never read again."""
    keep = {f"{p}-v{DATA_VERSION}" for p in ("quick", "full")}
    for d in (home / "data").glob("*"):
        if d.is_dir() and d.name not in keep:
            shutil.rmtree(d, ignore_errors=True)
        elif d.is_dir():
            for x in d.glob("*"):
                if x.name in ("background", "rir", "features") or (re.match(r"^(background|rir|features)-a\d+$", x.name) and not x.name.endswith(f"-a{AUG_VERSION}")):
                    shutil.rmtree(x, ignore_errors=True)


def real_speech(home: Path, hours: dict[str, float]):
    """Real read speech as 10 s WAV chunks in data/real/<split>/: English from LibriSpeech, German from MLS. "val"
    (the hours after "train" in the same downloads, other speakers) picks the best training step; "test" (other
    downloads) is only for the numbers in model.json. Each part is made again only when its hours change."""
    import soundfile as sf
    out = data_dir(home) / "real"
    dl = home / "downloads"
    for split in ("train", "test"):
        parts = (split, "val") if split == "train" else (split,)
        want = json.dumps({k: hours.get(k, 0) for k in parts})
        done = out / f".done-{split}"
        if done.exists() and done.read_text() == want:
            continue
        for k in parts:
            shutil.rmtree(out / k, ignore_errors=True)
        d = out / split
        d.mkdir(parents=True, exist_ok=True)
        cap = hours[split] * 3600
        val, vcap = out / "val", (hours.get("val", 0) * 3600 if split == "train" else 0)
        val.mkdir(parents=True, exist_ok=True)
        # English: stream the tarballs (one folder per speaker), stop at the cap.
        got, vgot, seen = 0.0, 0.0, set()
        for j, url in enumerate(LIBRISPEECH[split]):
            if got >= cap and vgot >= vcap:
                break
            tgz = fetch(url, dl / (f"librispeech-{split}.tar.gz" if j == 0 else f"librispeech-{split}-{j}.tar.gz"))
            with tarfile.open(tgz, "r:gz") as t:
                for m in t:
                    if got >= cap and vgot >= vcap:
                        break
                    if not m.name.endswith(".flac"):
                        continue
                    spk, to_val = Path(m.name).stem.split("-")[0], got >= cap
                    if to_val and spk in seen:
                        continue                            # no speaker in both training and validation
                    a, sr = sf.read(io.BytesIO(t.extractfile(m).read()), dtype="float32")
                    if sr != RATE:
                        continue
                    if not to_val:
                        seen.add(spk)
                    for i, c in enumerate(chunks(a)):
                        wav_write((val if to_val else d) / f"en_{Path(m.name).stem}_{i}.wav", c)
                        if to_val:
                            vgot += len(c) / RATE
                        else:
                            got += len(c) / RATE
        say("real speech", lang="en", split=split, hours=round(got / 3600, 2), val_hours=round(vgot / 3600, 2))
        # German: one parquet file of MLS.
        import pyarrow.parquet as pq
        got, vgot, seen = 0.0, 0.0, set()
        pf = pq.ParquetFile(fetch(MLS_DE[split], dl / f"mls-german-{split}.parquet"))
        for batch in pf.iter_batches(batch_size=64, columns=["audio", "id", "speaker_id"]):
            if got >= cap and vgot >= vcap:
                break
            for row in batch.to_pylist():
                if got >= cap and vgot >= vcap:
                    break
                spk, to_val = row["speaker_id"], got >= cap
                if to_val and spk in seen:
                    continue
                a, sr = sf.read(io.BytesIO(row["audio"]["bytes"]), dtype="float32")
                if a.ndim > 1:
                    a = a.mean(1)
                if sr != RATE:
                    from scipy.signal import resample_poly
                    a = resample_poly(a, RATE, sr).astype(np.float32)
                if not to_val:
                    seen.add(spk)
                for i, c in enumerate(chunks(a)):
                    wav_write((val if to_val else d) / f"de_{row['id']}_{i}.wav", c)
                    if to_val:
                        vgot += len(c) / RATE
                    else:
                        got += len(c) / RATE
        say("real speech", lang="de", split=split, hours=round(got / 3600, 2), val_hours=round(vgot / 3600, 2))
        done.write_text(want)
    return out


def colored_noise(n: int, beta: float, rng: np.random.Generator) -> np.ndarray:
    f = np.fft.rfftfreq(n)
    f[0] = f[1]
    spec = (rng.normal(size=len(f)) + 1j * rng.normal(size=len(f))) / f ** (beta / 2)
    a = np.fft.irfft(spec, n)
    return (a / (np.max(np.abs(a)) + 1e-9)).astype(np.float32)


def music(n: int, rng: np.random.Generator) -> np.ndarray:
    """A few bars of synthetic music: chords and a melody of harmonic tones with plucked or held envelopes over a kick
    and hi-hat, at a random tempo and key. Stands in for a radio or TV playing in the room."""
    from scipy.signal import lfilter
    out = np.zeros(n, dtype=np.float32)
    beat = 60 / rng.uniform(70, 160)
    root = 110 * 2 ** (rng.integers(0, 12) / 12)
    scale = [0, 2, 4, 5, 7, 9, 11] if rng.random() < 0.6 else [0, 2, 3, 5, 7, 8, 10]
    def tone(f, dur, pluck):
        m = int(dur * RATE)
        t = np.arange(m) / RATE
        h = rng.uniform(0.3, 0.8)
        x = sum(h ** k * np.sin(2 * np.pi * f * (k + 1) * t) for k in range(6))
        env = np.exp(-t * rng.uniform(3, 8)) if pluck else np.minimum(1, t * 30) * np.minimum(1, (dur - t) * 10 + 0.01)
        return (x * env).astype(np.float32)
    t0, pluck = 0.0, rng.random() < 0.5
    while t0 < n / RATE:
        i = int(t0 * RATE)
        deg = int(rng.integers(0, 7))
        for d in (0, 2, 4):                               # chord, one per bar
            note = scale[(deg + d) % 7] + 12 * ((deg + d) // 7)
            x = 0.25 * tone(root * 2 ** (note / 12), 4 * beat, pluck)
            out[i:i + len(x)] += x[: n - i]
        for b in range(4):                                # melody, drums
            j = int((t0 + b * beat) * RATE)
            if j >= n:
                break
            note = scale[int(rng.integers(0, 7))] + 12
            x = 0.4 * tone(2 * root * 2 ** (note / 12), beat * rng.choice([0.5, 1.0]), pluck)
            out[j:j + len(x)] += x[: n - j]
            k = np.arange(int(0.15 * RATE)) / RATE
            kick = np.sin(2 * np.pi * (50 + 80 * np.exp(-k * 30)) * k) * np.exp(-k * 20)
            out[j:j + len(kick)] += 0.6 * kick[: n - j].astype(np.float32)
            jh = j + int(beat * RATE / 2)
            if jh < n:
                hat = lfilter([1, -1], [1], rng.normal(size=int(0.05 * RATE))) * np.exp(-np.arange(int(0.05 * RATE)) / 200)
                out[jh:jh + len(hat)] += 0.15 * hat[: n - jh].astype(np.float32)
        t0 += 4 * beat
    return out


def room_rirs(out: Path, n: int, seed: int):
    """Room impulse responses by the image method (pyroomacoustics, MIT): rooms of 3 x 2.5 to 9 x 7 m with RT60 0.15
    to 0.8 s, the device on a table or shelf, the speaker 0.5 to 5 m away. The image sources stop at order 12; a
    noise tail with the room's decay continues the reverberation from there."""
    import pyroomacoustics as pra
    out.mkdir(parents=True, exist_ok=True)
    rng = np.random.default_rng(seed)
    made = 0
    while made < n:
        dims = rng.uniform([3.0, 2.5, 2.3], [9.0, 7.0, 3.2])
        rt60 = rng.uniform(0.15, 0.8)
        try:
            e_abs, order = pra.inverse_sabine(rt60, dims)
        except ValueError:
            continue
        mic = np.array([rng.uniform(0.3, dims[0] - 0.3), rng.uniform(0.3, dims[1] - 0.3), rng.uniform(0.7, 1.6)])
        src = np.array([rng.uniform(0.3, dims[0] - 0.3), rng.uniform(0.3, dims[1] - 0.3), rng.uniform(1.0, 1.8)])
        if not 0.5 <= np.linalg.norm(src - mic) <= 5.0:
            continue
        room = pra.ShoeBox(dims, fs=RATE, materials=pra.Material(e_abs), max_order=min(order, 12))
        room.add_source(src)
        room.add_microphone(mic)
        room.compute_rir()
        h = np.asarray(room.rir[0][0], dtype=np.float64)
        tail_n = int(rt60 * RATE)
        start = len(h)
        t = np.arange(tail_n) / RATE
        level = np.sqrt(np.mean(h[-RATE // 50:] ** 2)) if len(h) > RATE // 50 else 0.0
        tail = rng.normal(size=tail_n) * level * np.exp(-6.9 * t / rt60)
        h = np.concatenate([h, tail])[: start + tail_n]
        wav_write(out / f"room_{made:03d}.wav", (h / (np.max(np.abs(h)) + 1e-9) * 0.9).astype(np.float32))
        made += 1


def mic_response(clip: np.ndarray, rng: random.Random) -> np.ndarray:
    """A small microphone and its preamp: a random high-pass (60-300 Hz) and low-pass (3.8-7.5 kHz), each half of
    the time. Applied to positives and negatives alike, so filtering is no hint."""
    from scipy.signal import butter, sosfilt
    if rng.random() < 0.5:
        clip = sosfilt(butter(2, rng.uniform(60, 300), "highpass", fs=RATE, output="sos"), clip)
    if rng.random() < 0.5:
        clip = sosfilt(butter(4, rng.uniform(3800, 7500), "lowpass", fs=RATE, output="sos"), clip)
    return np.asarray(clip, dtype=np.float32)


def backgrounds(home: Path, real: Path):
    """Noise for the augmentation, one folder for training and one for testing: synthetic noise (white, pink, brown,
    mains hum, a fan), synthetic music and babble (two or three real speakers at once); and room impulse responses,
    again one set for training and one for testing."""
    base = aug_dir(home, "background")
    if (base / ".done").exists():
        return base
    for split, seed in (("train", 1), ("test", 2)):
        d = base / split
        d.mkdir(parents=True, exist_ok=True)
        rng = np.random.default_rng(seed)
        n = 10 * RATE
        for i in range(30):
            kind = i % 5
            if kind < 3:
                a = colored_noise(n, [0.0, 1.0, 2.0][kind], rng)
            elif kind == 3:
                t = np.arange(n) / RATE
                f0 = rng.choice([50.0, 60.0])
                a = sum(np.sin(2 * np.pi * f0 * k * t + rng.uniform(0, 6)) / k for k in range(1, 8)).astype(np.float32)
                a += 0.05 * colored_noise(n, 1.0, rng)
            else:
                from scipy.signal import lfilter
                a = lfilter([1.0], [1.0, -0.97], rng.normal(size=n)).astype(np.float32)
                a *= (1 + 0.2 * np.sin(2 * np.pi * rng.uniform(5, 30) * np.arange(n) / RATE)).astype(np.float32)
            wav_write(d / f"noise_{i:02d}.wav", 0.5 * a / (np.max(np.abs(a)) + 1e-9))
        speech = sorted((real / split).glob("*.wav"))
        for i in range(40):
            parts = [wav_read(p) for p in rng.choice(speech, size=int(rng.integers(2, 4)), replace=False)]
            m = np.zeros(n, dtype=np.float32)
            for p in parts:
                m[: min(n, len(p))] += p[:n]
            wav_write(d / f"babble_{i:02d}.wav", 0.5 * m / (np.max(np.abs(m)) + 1e-9))
        for i in range(20):
            a = music(n, rng)
            wav_write(d / f"music_{i:02d}.wav", 0.5 * a / (np.max(np.abs(a)) + 1e-9))
        room_rirs(aug_dir(home, "rir") / split, 200 if split == "train" else 50, seed + 10)
    (base / ".done").touch()
    return base


_VOICE: dict[str, object] = {}


def load_voice(home: Path, name: str):
    """A voice, downloaded once into <home>/voices and loaded once per run."""
    if name in _VOICE:
        return _VOICE[name]
    d = home / "voices"
    url = VOICES[name]
    p = fetch(url, d / name)
    fetch(GENERATOR_JSON if name.endswith(".pt") else url + ".json", d / (name + ".json"))
    _VOICE[name] = synth.voice(p)
    return _VOICE[name]


def voices_for(home: Path, lang: str):
    """(voice, share of the samples) for training a name of this language. Each voice says the name the way its own
    language does (ipa_for): the native voices, and the others as the accents a household has too. The English
    generator mixes two of its 904 speakers for every sample, VCTK adds 109 British speakers."""
    gen, vctk = load_voice(home, "en_US-libritts_r-medium.pt"), load_voice(home, "en_GB-vctk-medium.onnx")
    th, emo = load_voice(home, "de_DE-thorsten-medium.onnx"), load_voice(home, "de_DE-thorsten_emotional-medium.onnx")
    if lang == "en":
        return [(gen, 0.6), (vctk, 0.25), (th, 0.075), (emo, 0.075)]
    return [(th, 0.2), (emo, 0.25), (gen, 0.3), (vctk, 0.25)]


def test_voices(home: Path, lang: str):
    """The voices of every test set, whatever the training uses: only speakers no training hears (synth.py
    speaker_split) and Kerstin, a German voice kept for the test as a whole."""
    gen, vctk = load_voice(home, "en_US-libritts_r-medium.pt"), load_voice(home, "en_GB-vctk-medium.onnx")
    kerstin = load_voice(home, "de_DE-kerstin-medium.onnx")
    kerstin.role = "test"
    if lang == "de":
        return [(kerstin, 0.4), (gen, 0.35), (vctk, 0.25)]
    return [(gen, 0.45), (vctk, 0.35), (kerstin, 0.2)]


_IPA: dict[tuple[str, str], str] = {}


def ipa_for(voice, name: str, lang: str, ipa: str = "") -> str:
    """The name as this voice's language says it: the given IPA for voices of the name's language, else espeak-ng in
    the voice's own espeak voice."""
    if ipa and voice.lang == lang:
        return ipa
    key = (voice.espeak, name)
    if key not in _IPA:
        _IPA[key] = synth.phonemize([name], voice.espeak)[0]
    return _IPA[key]


def speak(voices, texts, out: Path, count: int, part: str, seed: int):
    """count clips over the voices by their share (voices without speakers for this part left out). texts(voice):
    the IPA strings that voice says, in its own phonemes."""
    if (out / ".done").exists():
        return out
    shutil.rmtree(out, ignore_errors=True)
    voices = [(v, sh) for v, sh in voices if v.speaker_ids(part)]
    total, left = sum(sh for _, sh in voices), count
    for i, (v, share) in enumerate(voices):
        k = left if i == len(voices) - 1 else int(round(count * share / total))
        v.generate(texts(v), out, k, part=part, seed=seed + i, prefix=f"v{i}_")
        left -= k
    (out / ".done").touch()
    return out


def near_split(voice, name: str, lang: str, ipa: str) -> tuple[list[str], list[str]]:
    """Near misses of the name as this voice says it: 100 for training and validation, 20 others for the test."""
    near = synth.near_misses(ipa_for(voice, name, lang, ipa), 120, seed=7)
    random.Random(9).shuffle(near)
    return near[:100], near[100:]


def sentence_negatives(home: Path, lang: str, n_train: int, n_test: int):
    """Random sentences in the language, spoken by its voices (shared by every name of that language)."""
    base = data_dir(home) / "sentences" / lang
    if (base / ".done").exists():
        return base
    words = (HERE / f"words_{lang}.txt").read_text().split()
    lines = synth.sentences(words, 400, seed=11)
    ipa: dict[str, list[str]] = {}
    said = lambda v: ipa.setdefault(v.espeak, synth.phonemize(lines, v.espeak))     # each voice in its own phonemes
    speak(voices_for(home, lang), lambda v: said(v)[:340], base / "train", n_train, "train", 100)
    speak(test_voices(home, lang), lambda v: said(v)[340:], base / "test", n_test, "test", 200)
    (base / ".done").touch()
    return base


# ---------------------------------------------------------------------------------------------------------------
# Features (microWakeWord's spectrograms, stored as RaggedMmap folders)
# ---------------------------------------------------------------------------------------------------------------
def augmenter(home: Path, split: str, duration_s: float | None, jitter=(0.0, 0.0), strong=True):
    from microwakeword.audio.augmentation import Augmentation
    p = {"SevenBandParametricEQ": 0.25, "TanhDistortion": 0.05, "PitchShift": 0.25, "BandStopFilter": 0.1, "AddColorNoise": 0.2,
         "AddBackgroundNoise": 0.75 if strong else 0.4, "Gain": 1.0, "GainTransition": 0.2, "RIR": 0.7 if strong else 0.5}
    return Augmentation(augmentation_duration_s=duration_s, augmentation_probabilities=p,
                        impulse_paths=[str(aug_dir(home, "rir") / split)], background_paths=[str(aug_dir(home, "background") / split)],
                        background_min_snr_db=-5, background_max_snr_db=15, min_gain_db=-25, max_gain_db=0,
                        min_jitter_s=jitter[0], max_jitter_s=jitter[1])


def spectrograms(wavs: list[Path], aug, repeat: int, slide: int | None, split_s: float | None = None):
    from microwakeword.audio.audio_utils import generate_features_for_clip
    rng = random.Random(len(wavs) * 7 + repeat)
    for _ in range(repeat):
        for p in wavs:
            clip = wav_read(p)
            if aug is not None:
                clip = mic_response(aug.augment_clip(clip), rng)
            s = generate_features_for_clip(clip, 10)
            if split_s is not None:
                n = int(split_s * 100)
                for i in range(0, max(1, s.shape[0] - n + 1), n):
                    yield s[i:i + n]
            elif slide:
                length = s.shape[0] - slide + 1
                if length <= 0:
                    continue
                for i in range(slide):
                    yield s[i:i + length]
            else:
                yield s


def long_spectrograms(wavs: list[Path], group_s: float = 300.0, warm_s: float = 1.0):
    """Features of consecutive files as continuous streams of about `group_s`, without the first `warm_s` of each:
    a fresh frontend has no noise estimate yet and lifts the start of speech far above what the device, which
    listens continuously, ever sees. Per file, the validation counted those starts as false accepts and picked
    the training step by them."""
    from microwakeword.audio.audio_utils import generate_features_for_clip
    buf, n = [], 0
    for i, p in enumerate(wavs):
        a = wav_read(p)
        buf.append(a); n += len(a)
        if n >= group_s * RATE or i == len(wavs) - 1:
            yield generate_features_for_clip(np.concatenate(buf), 10)[int(warm_s * 100):]
            buf, n = [], 0


def to_mmap(out: Path, gen):
    from mmap_ninja.ragged import RaggedMmap
    if out.exists():
        return
    tmp = out.with_name(out.name + ".tmp")
    shutil.rmtree(tmp, ignore_errors=True)
    tmp.parent.mkdir(parents=True, exist_ok=True)
    RaggedMmap.from_generator(out_dir=str(tmp), sample_generator=gen, batch_size=200, verbose=False)
    tmp.rename(out)


def shared_features(home: Path, real: Path):
    """Real speech (training: random 1.5 s pieces; validation/testing ambient: whole hours, for false accepts per hour),
    the sentence negatives and noise alone."""
    f = aug_dir(home, "features")
    rng = random.Random(5)
    train = sorted((real / "train").glob("*.wav"))
    test = sorted((real / "test").glob("*.wav"))
    rng.shuffle(test)
    to_mmap(f / "speech" / "training" / "speech_mmap", spectrograms(train, augmenter(home, "train", None, strong=False), 1, None))
    # validation_ambient picks the best training step (other speakers than the training part); evaluate() measures on
    # "test". microWakeWord's own test of the converted model gets a few minutes only: evaluate() is the real one.
    to_mmap(f / "speech" / "validation_ambient" / "speech_mmap", long_spectrograms(sorted((real / "val").glob("*.wav"))))
    to_mmap(f / "speech" / "testing_ambient" / "speech_mmap", long_spectrograms(sorted(test[:30])))
    noise = sorted((aug_dir(home, "background") / "train").glob("*.wav"))
    noise = [x for x in noise if not x.name.startswith("babble")]
    to_mmap(f / "noise" / "training" / "noise_mmap", spectrograms(noise, augmenter(home, "train", None, strong=False), 3, None))
    for lang in ("de", "en"):
        s = data_dir(home) / "sentences" / lang
        if (s / ".done").exists():
            to_mmap(f / f"sentences_{lang}" / "training" / "sentences_mmap", spectrograms(sorted((s / "train").glob("*.wav")), augmenter(home, "train", None), 2, None))
    return f


# ---------------------------------------------------------------------------------------------------------------
# One name
# ---------------------------------------------------------------------------------------------------------------
def slugify(name: str) -> str:
    s = unicodedata.normalize("NFKD", name.lower().replace("ß", "ss")).encode("ascii", "ignore").decode()
    return re.sub(r"[^a-z0-9]+", "_", s).strip("_") or "name"


def probabilities(tflite: Path, audio: np.ndarray) -> np.ndarray:
    """The quantised streaming model run the way the firmware does (wake_tflm.cpp): pymicro-features frontend, int8
    input, one probability (0..1) every `stride` feature frames (30 ms), from a fresh model state."""
    from ai_edge_litert.interpreter import Interpreter
    from pymicro_features import MicroFrontend
    it = Interpreter(model_path=str(tflite))
    it.allocate_tensors()
    ind, outd = it.get_input_details()[0], it.get_output_details()[0]
    stride = ind["shape"][1]
    scale, zero = ind["quantization"]
    fe = MicroFrontend()
    pcm = (np.clip(audio, -1, 1) * 32767).astype(np.int16).tobytes()
    feats, i = [], 0
    while i + 320 <= len(pcm):
        r = fe.process_samples(pcm[i:i + 320])
        i += r.samples_read * 2
        if r.features:
            feats.append(r.features)
    probs = []
    for k in range(0, len(feats) - stride + 1, stride):
        x = np.array(feats[k:k + stride], dtype=np.float32)
        q = np.clip(np.round(x / scale + zero), -128, 127).astype(np.int8)
        it.set_tensor(ind["index"], q[None])
        it.invoke()
        probs.append(it.get_tensor(outd["index"])[0][0] / 255.0)
    return np.array(probs, dtype=np.float32)


def window_mean(p: np.ndarray, window: int) -> np.ndarray:
    """The firmware's score: the mean of the last `window` probabilities."""
    if len(p) < window:
        return np.zeros(1, dtype=np.float32)
    return np.convolve(p, np.ones(window) / window, mode="valid")


def false_accepts(means: list[np.ndarray], cutoff: float, refractory_steps: int = 67) -> int:
    """Detections like the firmware counts them: crossing the cutoff, then 2 s (67 steps of 30 ms) refractory."""
    n = 0
    for m in means:
        i = 0
        while i < len(m):
            if m[i] >= cutoff:
                n += 1; i += refractory_steps
            else:
                i += 1
    return n


WINDOWS = (3, 5, 7, 10, 15, 20)  # sliding windows tried (the firmware takes 1..20; okay_nabu uses 5)
CUTOFFS = [round(x / 100, 2) for x in range(30, 100)] + [0.995]


EVAL_WORKERS = max(1, min(8, (os.cpu_count() or 2) - 2))


def _clip_probabilities(job: tuple[str, str, bool]) -> np.ndarray:
    tflite, path, pad = job
    x = wav_read(Path(path))
    if pad:
        z = np.zeros(RATE // 2, dtype=np.float32)
        x = np.concatenate([z, x, z])
    return probabilities(Path(tflite), x)


def _streams(tflite: Path, paths: list[Path], pad: bool) -> list[np.ndarray]:
    """probabilities() of many files, in parallel processes (10 h of speech take a few minutes instead of 20)."""
    import multiprocessing as mp
    from concurrent.futures import ProcessPoolExecutor
    if not paths:
        return []
    with ProcessPoolExecutor(max_workers=EVAL_WORKERS, mp_context=mp.get_context("spawn")) as ex:
        return list(ex.map(_clip_probabilities, [(str(tflite), str(p), pad) for p in paths], chunksize=16))


def _speech_probabilities(job: tuple[str, list[str], str]) -> np.ndarray:
    """One continuous stream of consecutive speech files, like the device that listens all day: the frontend's noise
    estimate and the model's state carry on from file to file. `warm` (the file before) runs first and is not counted:
    a fresh frontend starts with no noise estimate and lifts the first second of speech so much that read sentences
    fired the model right at their start (the first version's false accepts were mostly that)."""
    tflite, paths, warm = job
    w = wav_read(Path(warm)) if warm else np.zeros(0, dtype=np.float32)
    x = np.concatenate([w] + [wav_read(Path(p)) for p in paths])
    return probabilities(Path(tflite), x)[len(w) // 480:]


def _speech_streams(tflite: Path, paths: list[Path]) -> list[np.ndarray]:
    import multiprocessing as mp
    from concurrent.futures import ProcessPoolExecutor
    if not paths:
        return []
    n = min(len(paths), EVAL_WORKERS * 4)
    groups = [paths[len(paths) * i // n: len(paths) * (i + 1) // n] for i in range(n)]
    jobs = [(str(tflite), [str(p) for p in g], str(groups[i - 1][-1])) for i, g in enumerate(groups)]
    with ProcessPoolExecutor(max_workers=EVAL_WORKERS, mp_context=mp.get_context("spawn")) as ex:
        return list(ex.map(_speech_probabilities, jobs))


def measure(tflite: Path, sets: dict[str, list[Path]], long: list[Path]) -> dict:
    """Probability streams of every test clip (half a second of silence on each side) and of the real speech (in
    continuous streams), then, for each window and cutoff, the share of clips of each set that fire and the false
    accepts per hour."""
    streams = {k: _streams(tflite, v, True) for k, v in sets.items()}
    long_p = _speech_streams(tflite, long)
    seconds = 0.0
    for p in long:
        with wave.open(str(p), "rb") as w:
            seconds += w.getnframes() / RATE
    hours = seconds / 3600
    tables = {}
    for w in WINDOWS:
        peaks = {k: np.array([window_mean(x, w).max() for x in v]) for k, v in streams.items()}
        means = [window_mean(x, w) for x in long_p]
        rows = []
        for c in CUTOFFS:
            row = {"cutoff": c, "fa_per_hour": false_accepts(means, c) / hours}
            row.update({k: float((pk >= c).mean()) if len(pk) else None for k, pk in peaks.items()})
            rows.append(row)
        tables[w] = rows
    return {"hours": hours, "counts": {k: len(v) for k, v in sets.items()}, "tables": tables}


def choose(m: dict, max_fa: float, max_near: float) -> dict:
    """The operating point: of all windows and cutoffs with at most `max_fa` false accepts per hour of real speech
    and at most `max_near` of the near misses accepted, the one with the highest recall (then fewer false accepts,
    then the smaller window: it answers sooner). If none qualifies, the one with the fewest false accepts."""
    rows = [dict(r, window=w) for w, t in m["tables"].items() for r in t]
    ok = [r for r in rows if r["fa_per_hour"] <= max_fa and r["near"] <= max_near]
    if ok:
        return dict(max(ok, key=lambda r: (r["recall"], -r["fa_per_hour"], -r["window"])), within_limits=True)
    return dict(min(rows, key=lambda r: (r["fa_per_hour"], -r["recall"])), within_limits=False)


SAY_SKIP = {"Albert", "Bad News", "Bahh", "Bells", "Boing", "Bubbles", "Cellos", "Good News", "Jester", "Organ",
            "Superstar", "Trinoids", "Whisper", "Wobble", "Zarvox", "Fred", "Junior", "Ralph", "Kathy"}


def say_clips(name: str, lang: str, out: Path) -> list[Path]:
    """The name spoken by the Mac's own voices (another speech engine than any training voice) at three speaking
    rates: a check that the model learnt the name, not Piper's sound. macOS only; empty elsewhere."""
    if (out / ".done").exists():
        return sorted(out.glob("*.wav"))
    if not shutil.which("say"):
        return []
    out.mkdir(parents=True, exist_ok=True)
    voices = set()
    for line in subprocess.run(["say", "-v", "?"], capture_output=True, text=True).stdout.splitlines():
        m = re.match(r"^(.+?)\s+([a-z]{2})_[A-Z]{2}\s+#", line)
        if m and m.group(2) == lang and m.group(1).strip() not in SAY_SKIP:
            voices.add(m.group(1).strip())
    for v in sorted(voices):
        for rate in (150, 185, 220):
            f = out / f"{slugify(v)}_{rate}.wav"
            r = subprocess.run(["say", "-v", v, "-r", str(rate), "--data-format=LEI16@16000", "-o", str(f), name], capture_output=True)
            if r.returncode or not f.exists():
                f.unlink(missing_ok=True)
                continue
            a = wav_read(f)
            m = float(np.max(np.abs(a))) if a.size else 0
            if m < 1e-3:
                f.unlink(); continue
            wav_write(f, a * (0.9 / m))
    (out / ".done").touch()
    return sorted(out.glob("*.wav"))


def eval_sets(home: Path, run: Path, name: str, ipa: str, lang: str, q: bool) -> dict[str, list[Path]]:
    # ipa: the IPA the owner gave (--ipa), else "": each voice then says the name in its own espeak phonemes.
    """The test sets, the same for every training of a name (kept in <home>/eval, outside the run, so a retrain with
    other settings is measured on the same clips): held-out voices saying the name, clean and in test noise and rooms;
    the Mac's voices saying it; held-out voices saying similar sounding words."""
    e = home / "eval" / (run.name + ("-quick" if q else ""))
    files = lambda d: sorted(d.glob("*.wav"))
    tv = test_voices(home, lang)
    speak(tv, lambda v: [ipa_for(v, name, lang, ipa)], e / "pos", 300 if q else 500, "test", 3)
    speak(tv, lambda v: near_split(v, name, lang, ipa)[1], e / "near", 200, "test", 5)
    noisy = e / "pos_noisy"
    if not (noisy / ".done").exists():
        shutil.rmtree(noisy, ignore_errors=True); noisy.mkdir(parents=True)
        np.random.seed(13); random.seed(13)
        aug = augmenter(home, "test", None)
        for p in files(e / "pos"):
            wav_write(noisy / p.name, aug.augment_clip(wav_read(p)))
        (noisy / ".done").touch()
    return {"recall": files(e / "pos"), "recall_noisy": files(noisy), "near": files(e / "near"),
            "recall_mac": say_clips(name, lang, e / "mac")}


def evaluate(home: Path, tflite: Path, run: Path, name: str, ipa: str, lang: str, q: bool, max_fa: float, max_near: float,
             own: list[Path] = ()) -> tuple[dict, dict]:
    """Our own check, the firmware's way, on what training never saw: the operating point and the full tables.
    own: held-out real wakes of the household (recall_personal)."""
    sets = eval_sets(home, run, name, ipa, lang, q)
    if own:
        sets["recall_personal"] = list(own)
    sent = sorted((data_dir(home) / "sentences" / lang / "test").glob("*.wav"))
    m = measure(tflite, dict(sets, sentences=sent), sorted((data_dir(home) / "real" / "test").glob("*.wav")))
    return choose(m, max_fa, max_near), m


def prepare(a, home: Path):
    """Shared data (once per <home>) and this name's run folder and phonemes."""
    global PROFILE
    PROFILE = "quick" if a.quick else "full"
    run = home / "runs" / f"{slugify(a.name)}-{a.lang}"
    if a.fresh:
        shutil.rmtree(run, ignore_errors=True)
    run.mkdir(parents=True, exist_ok=True)
    ipa = a.ipa or synth.phonemize([a.name], a.lang)[0]
    say("phonemes", ipa=ipa)
    q = a.quick
    drop_old_data(home)
    real = real_speech(home, {"train": 0.5 if q else 9.0, "val": 0.25 if q else 0.5, "test": 0.5 if q else 5.0})
    backgrounds(home, real)
    sentence_negatives(home, a.lang, 600 if q else 2500, 100 if q else 300)
    say("shared data ready")
    return run, ipa, real


def personal_clips(a) -> dict[str, list[Path]]:
    """The household's own recordings (--personal, the relay's <data>/wakeword/personal/<bot>): "wake" holds real wakes
    and wakes the model nearly missed (the clip ends 0.2 s after the moment of detection), "near" sounds that nearly
    woke it and were not the name. Every fifth wake is kept back to measure recall on real voices."""
    if not a.personal:
        return {"wake_train": [], "wake_test": [], "near": []}
    d = Path(a.personal)
    wakes = sorted((d / "wake").glob("*.wav"))
    return {"wake_train": [w for i, w in enumerate(wakes) if i % 5 != 4], "wake_test": [w for i, w in enumerate(wakes) if i % 5 == 4],
            "near": sorted((d / "near").glob("*.wav"))}


def train_name(a, home: Path):
    run, ipa, real = prepare(a, home)
    q = a.quick
    feats = shared_features(home, real)
    say("shared features ready")
    n_pos, n_near = (1200, 800) if q else (5000, 3000)

    vs, tv = voices_for(home, a.lang), test_voices(home, a.lang)
    pos = run / "positives"
    said = lambda v: [ipa_for(v, a.name, a.lang, a.ipa)]
    speak(vs, said, pos / "train", n_pos, "train", 1)
    speak(tv, said, pos / "val", max(150, n_pos // 20), "val", 2)
    nn = run / "near"
    speak(vs, lambda v: near_split(v, a.name, a.lang, a.ipa)[0], nn / "train", n_near, "train", 4)
    speak(tv, lambda v: near_split(v, a.name, a.lang, a.ipa)[0], nn / "val", 100, "val", 5)
    say("speech generated", positives=n_pos, near_misses=n_near)

    f = run / "features"
    files = lambda d: sorted(d.glob("*.wav"))
    aug_tr = augmenter(home, "train", 3.2, (0.195, 0.205))
    aug_te = augmenter(home, "test", 3.2, (0.195, 0.205))
    to_mmap(f / "positives" / "training" / "pos_mmap", spectrograms(files(pos / "train"), aug_tr, 2, 10))
    to_mmap(f / "positives" / "validation" / "pos_mmap", spectrograms(files(pos / "val"), aug_te, 1, 10))
    # microWakeWord tests the converted model on "testing"; ours (evaluate) is the real test, so this one stays tiny.
    to_mmap(f / "positives" / "testing" / "pos_mmap", spectrograms(files(pos / "val")[:20], aug_te, 1, 1))
    to_mmap(f / "near" / "training" / "near_mmap", spectrograms(files(nn / "train"), aug_tr, 2, 5))
    to_mmap(f / "near" / "validation" / "near_mmap", spectrograms(files(nn / "val"), aug_te, 1, 5))
    own = personal_clips(a)
    if own["wake_train"]:                     # real wakes: about a sixth of the positive spectrograms, however few
        reps = max(2, min(20, round(0.4 * n_pos / len(own["wake_train"]))))
        to_mmap(f / "personal" / "training" / "wake_mmap", spectrograms(own["wake_train"], augmenter(home, "train", 3.2), reps, 10))
    if own["near"]:
        to_mmap(f / "personal_near" / "training" / "near_mmap", spectrograms(own["near"], augmenter(home, "train", 3.2), 4, 5))
    say("features ready", personal_wakes=len(own["wake_train"]), personal_near=len(own["near"]))

    import yaml
    steps = a.steps or (4000 if q else 20000)
    other = "en" if a.lang == "de" else "de"
    feature_sets = [
        {"features_dir": str(f / "positives"), "sampling_weight": 2.0, "penalty_weight": 1.0, "truth": True, "truncation_strategy": "truncate_start", "type": "mmap"},
        {"features_dir": str(f / "near"), "sampling_weight": 3.0, "penalty_weight": 1.0, "truth": False, "truncation_strategy": "truncate_start", "type": "mmap"},
        {"features_dir": str(feats / "speech"), "sampling_weight": 8.0, "penalty_weight": 1.0, "truth": False, "truncation_strategy": "random", "type": "mmap"},
        {"features_dir": str(feats / "noise"), "sampling_weight": 2.0, "penalty_weight": 1.0, "truth": False, "truncation_strategy": "random", "type": "mmap"},
        {"features_dir": str(feats / f"sentences_{a.lang}"), "sampling_weight": 4.0, "penalty_weight": 1.0, "truth": False, "truncation_strategy": "random", "type": "mmap"},
    ]
    if own["wake_train"]:
        feature_sets.append({"features_dir": str(f / "personal"), "sampling_weight": 1.0, "penalty_weight": 1.0, "truth": True, "truncation_strategy": "truncate_start", "type": "mmap"})
    if own["near"]:
        feature_sets.append({"features_dir": str(f / "personal_near"), "sampling_weight": 1.0, "penalty_weight": 1.0, "truth": False, "truncation_strategy": "truncate_start", "type": "mmap"})
    if (feats / f"sentences_{other}").exists():
        feature_sets.append({"features_dir": str(feats / f"sentences_{other}"), "sampling_weight": 2.0, "penalty_weight": 1.0, "truth": False, "truncation_strategy": "random", "type": "mmap"})
    train_dir = run / "model"
    if a.fresh or not (train_dir / "best_weights.weights.h5").exists():
        shutil.rmtree(train_dir, ignore_errors=True)
    cfg = {
        "window_step_ms": 10, "train_dir": str(train_dir), "features": feature_sets,
        # Two stages: microWakeWord's 0.001, then a tenth of it for half as long. With 0.001 to the end the validation
        # false accepts of neighbouring checkpoints jumped between 1 and 24 per hour; the smaller steps settle them.
        "training_steps": [steps, steps // 2], "positive_class_weight": [1], "negative_class_weight": [20], "learning_rates": [0.001, 0.0001],
        # SpecAugment with microWakeWord's own defaults (two masks of up to 5 frames and 5 channels; the notebook turns
        # them off): the model must not hang on one part of a synthetic voice's spectrum.
        "batch_size": 128, "time_mask_max_size": [5], "time_mask_count": [2], "freq_mask_max_size": [5], "freq_mask_count": [2],
        "eval_step_interval": 500, "clip_duration_ms": 1500, "target_minimization": 0.9, "minimization_metric": None,
        "maximization_metric": "average_viable_recall",
    }
    (run / "training.yaml").write_text(yaml.dump(cfg))
    say("training", steps=steps + steps // 2)
    cmd = [sys.executable, "-m", "microwakeword.model_train_eval", "--training_config", str(run / "training.yaml"),
           "--train", "1" if not (train_dir / "tflite_stream_state_internal_quant").exists() else "0", "--restore_checkpoint", "1",
           "--test_tf_nonstreaming", "0", "--test_tflite_nonstreaming", "0", "--test_tflite_nonstreaming_quantized", "0",
           "--test_tflite_streaming", "0", "--test_tflite_streaming_quantized", "1", "--use_weights", "best_weights",
           "mixednet", "--pointwise_filters", "64,64,64,64", "--repeat_in_block", "1,1,1,1",
           "--mixconv_kernel_sizes", "[5],[7,11],[9,15],[23]", "--residual_connection", "0,0,0,0",
           "--first_conv_filters", "32", "--first_conv_kernel_size", "5", "--stride", "3"]
    with open(run / "train.log", "w") as log:
        r = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, cwd=run)
    if r.returncode:
        tail = (run / "train.log").read_text()[-1500:]
        raise SystemExit(f"microWakeWord training failed ({r.returncode}):\n{tail}")
    tfl = train_dir / "tflite_stream_state_internal_quant" / "stream_state_internal_quant.tflite"
    say("trained", bytes=tfl.stat().st_size)
    # The generated speech and its features are only for this run: a few GB per name.
    size = sum(p.stat().st_size for p in run.rglob("*") if p.is_file())
    if not a.keep:
        for d in (pos, nn, f):
            shutil.rmtree(d, ignore_errors=True)
    publish(a, home, run, ipa, tfl, extra={"steps": steps + steps // 2, "run_gb": round(size / 1e9, 2)})


def publish(a, home: Path, run: Path, ipa: str, tfl: Path, extra: dict | None = None):
    """Evaluates the model and writes model.tflite and model.json (the operating point the device uses) into --out."""
    best, m = evaluate(home, tfl, run, a.name, a.ipa, a.lang, a.quick, a.max_fa, a.max_near, personal_clips(a)["wake_test"])
    say("evaluated", **{k: (round(v, 4) if isinstance(v, float) else v) for k, v in best.items()}, hours=round(m["hours"], 2))
    out = Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    data = tfl.read_bytes()
    shutil.copyfile(tfl, out / "model.tflite")
    r4 = lambda v: None if v is None else round(v, 4)
    manifest = {
        "type": "micro", "wake_word": a.name, "ipa": ipa, "trained_languages": [a.lang], "version": 2,
        "author": "OpenHomeHub wake word trainer", "model": "model.tflite", "sha256": hashlib.sha256(data).hexdigest(), "bytes": len(data),
        "micro": {"probability_cutoff": best["cutoff"], "feature_step_size": 10, "sliding_window_size": best["window"], "tensor_arena_size": 0},
        # recall: held-out Piper voices, clean; recall_noisy: the same in test noise and rooms; recall_mac: the Mac's
        # voices; near_miss_accepts: held-out voices saying similar words; fa_per_hour: real speech none of it trained on.
        "quality": {"recall": r4(best["recall"]), "recall_noisy": r4(best["recall_noisy"]), "recall_mac": r4(best["recall_mac"]),
                    "fa_per_hour": round(best["fa_per_hour"], 3), "near_miss_accepts": r4(best["near"]), "sentence_accepts": r4(best["sentences"]),
                    "test_positives": m["counts"]["recall"], "test_mac": m["counts"]["recall_mac"], "test_near_misses": m["counts"]["near"],
                    "test_sentences": m["counts"]["sentences"], "test_speech_hours": round(m["hours"], 2), "within_limits": best["within_limits"],
                    **({"recall_personal": r4(best["recall_personal"]), "test_personal": m["counts"]["recall_personal"]} if "recall_personal" in best else {})},
        "tables": {str(w): [{k: r4(v) if isinstance(v, float) else v for k, v in r.items()} for r in t] for w, t in m["tables"].items()},
        "train_seconds": round(time.time() - T0), **(extra or {}),
    }
    (out / "model.json").write_text(json.dumps(manifest, indent=1, ensure_ascii=False))
    say("done", out=str(out))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--home", required=True); ap.add_argument("--name", required=True); ap.add_argument("--lang", default="de", choices=["de", "en"])
    ap.add_argument("--out", required=True); ap.add_argument("--ipa", default="")
    ap.add_argument("--steps", type=int, default=0); ap.add_argument("--max-fa", type=float, default=0.5); ap.add_argument("--max-near", type=float, default=0.10)
    ap.add_argument("--quick", action="store_true", help="small data and 4000 steps, to try the pipeline")
    ap.add_argument("--keep", action="store_true", help="keep the generated speech and features of this run")
    ap.add_argument("--fresh", action="store_true", help="start this name again from scratch")
    ap.add_argument("--personal", default="", help="the household's recordings: <dir>/wake/*.wav and <dir>/near/*.wav (16 kHz mono)")
    ap.add_argument("--evaluate", default="", help="only evaluate this .tflite model (the test sets of --name) and write --out")
    a = ap.parse_args()
    if not shutil.which("espeak-ng"):
        raise SystemExit("espeak-ng is missing: brew install espeak-ng")
    if a.evaluate:
        run, ipa, _ = prepare(a, Path(a.home))
        publish(a, Path(a.home), run, ipa, Path(a.evaluate))
    else:
        train_name(a, Path(a.home))


if __name__ == "__main__":
    main()
