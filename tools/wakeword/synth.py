"""Synthetic speech for wake-word training: many voices saying a word or sentences, as 16 kHz mono WAV files.

Two kinds of Piper voices:
  Generator   a VITS generator (.pt) whose speaker embeddings can be mixed: en_US-libritts_r-medium (904 English
              speakers from LibriTTS-R). Every sample mixes two speakers (SLERP of their embeddings), so every sample
              has a new voice.
  OnnxVoice   an exported Piper voice (.onnx), one speaker or several (sid): en_GB-vctk-medium (109 English
              speakers), thorsten, thorsten_emotional, kerstin ...
Text becomes phonemes with the espeak-ng program (run as a separate process) in each voice's own espeak voice, or the
caller passes IPA itself for the voices of its language. A voice given phonemes of another language or accent says
something else (an English voice given German "kˈiːrɑː" says "Kia" or "Y'all", a British one given American "nˈoʊvə"
says "Never"), so an English voice says a German name the English way, which is what English speakers do too.

Speakers are split for training, validation and testing (speaker_split): of a voice with ten or more speakers one in
ten is kept for validation and another one in ten for the test, never trained on; a voice with fewer speakers is
training-only. A voice can also be kept for the test as a whole (role "test"). So the recall a model reports is
always on voices it has never heard.

The generation follows rhasspy/piper-sample-generator (MIT, Michael Hansen); the model classes come from its
piper_train package, which train.sh puts on PYTHONPATH. Nothing of piper-tts is imported.
"""
from __future__ import annotations

import itertools
import json
import math
import random
import re
import subprocess
import unicodedata
import wave
from pathlib import Path

import numpy as np
from scipy.signal import resample_poly

ESPEAK_VOICE = {"de": "de", "en": "en-us"}


def phonemize(lines: list[str], lang: str) -> list[str]:
    """IPA for each line (espeak-ng --ipa) with the espeak voice of a language ("de", "en") or an espeak voice name
    ("en-gb-x-rp"). Punctuation inside a line becomes a pause (a space)."""
    out = []
    for line in lines:
        r = subprocess.run(["espeak-ng", "-q", "--ipa", "-v", ESPEAK_VOICE.get(lang, lang)], input=line, capture_output=True, text=True, check=True)
        out.append(" ".join(x.strip() for x in r.stdout.splitlines() if x.strip()))
    return out


def phoneme_ids(ipa: str, id_map: dict, clusters: list[str] = ()) -> list[int]:
    """Piper's phoneme ids: each NFD character, with "_" between, framed by "^" and "$". Voices from Piper 1.5 also
    have ids for vowel clusters such as "aɪ" (the config's vowel_clusters)."""
    ids = list(id_map["^"]) + list(id_map["_"])
    s, i = unicodedata.normalize("NFD", ipa), 0
    while i < len(s):
        hit = next((c for c in clusters if s.startswith(c, i) and c in id_map), None)
        ch = hit or s[i]
        i += len(ch)
        if ch in id_map:
            ids += list(id_map[ch]) + list(id_map["_"])
    return ids + list(id_map["$"])


# Speaking rate (VITS length scale: >1 is slower) and the two noise scales, drawn for every sample (Generator: every
# batch). Wider than Piper's defaults: people say a name fast, slow, flat or sung out.
LENGTH = (0.7, 1.45)
NOISE = (0.4, 0.9)
NOISE_W = (0.5, 1.1)


HELD_OUT = {"val": 3, "test": 7}


def speaker_split(n: int, part: str) -> list[int]:
    """Speakers by part: of a voice with ten or more speakers, id % 10 == 3 for validation (picking the best training
    step), id % 10 == 7 for the test, the other 8 in 10 for training. A voice with fewer speakers is training-only."""
    if n < 10:
        return list(range(n)) if part == "train" else []
    if part in HELD_OUT:
        return [s for s in range(n) if s % 10 == HELD_OUT[part]]
    return [s for s in range(n) if s % 10 not in HELD_OUT.values()]


def _slerp(v1, v2, t: float):
    import torch
    n1, n2 = v1 / torch.norm(v1, dim=-1, keepdim=True), v2 / torch.norm(v2, dim=-1, keepdim=True)
    dot = (n1 * n2).sum(-1)
    if (torch.abs(dot) > 0.9995).any():
        return (1 - t) * v1 + t * v2
    theta = torch.acos(dot)
    s1, s2 = torch.sin(theta - theta * t) / torch.sin(theta), torch.sin(theta * t) / torch.sin(theta)
    return s1.unsqueeze(-1) * v1 + s2.unsqueeze(-1) * v2


class Voice:
    """What every voice has: its espeak voice and language (a voice speaks only IPA from its own espeak voice: an
    English model given German IPA, or a British one given American IPA, says something else), and its role:
    "train" (speakers split by speaker_split) or "test" (a whole voice no training ever hears)."""
    espeak = "en-us"
    role = "train"

    @property
    def lang(self) -> str:
        return self.espeak[:2]

    def speaker_ids(self, part: str) -> list[int]:
        if self.role == "test":
            return list(range(self.speakers)) if part == "test" else []
        return speaker_split(self.speakers, part)


class OnnxVoice(Voice):
    """A Piper voice (.onnx with its .onnx.json) run with onnxruntime: one speaker, or several (sid)."""
    def __init__(self, model_path: Path):
        import onnxruntime as ort
        self.cfg = json.loads(Path(str(model_path) + ".json").read_text())
        opts = ort.SessionOptions(); opts.intra_op_num_threads = 4
        self.sess = ort.InferenceSession(str(model_path), opts, providers=["CPUExecutionProvider"])
        self.multi = any(i.name == "sid" for i in self.sess.get_inputs())
        self.rate = self.cfg["audio"]["sample_rate"]
        self.speakers = self.cfg.get("num_speakers", 1)
        self.clusters = ["".join(c) for c in self.cfg.get("vowel_clusters", [])]
        self.espeak = self.cfg.get("espeak", {}).get("voice", "en-us")

    def generate(self, ipa: list[str], out_dir: Path, count: int, part: str = "train", seed: int = 0, prefix: str = "", **_) -> int:
        out_dir.mkdir(parents=True, exist_ok=True)
        rng = random.Random(seed)
        speakers = self.speaker_ids(part)
        if not speakers:
            return 0
        texts = itertools.cycle([phoneme_ids(p, self.cfg["phoneme_id_map"], self.clusters) for p in ipa])
        for n in range(count):
            ids = next(texts)
            feed = {"input": np.array([ids], dtype=np.int64), "input_lengths": np.array([len(ids)], dtype=np.int64),
                    "scales": np.array([rng.uniform(*NOISE), rng.uniform(*LENGTH), rng.uniform(*NOISE_W)], dtype=np.float32)}
            if self.multi:
                feed["sid"] = np.array([rng.choice(speakers)], dtype=np.int64)
            a = self.sess.run(None, feed)[0].squeeze()
            write_wav(out_dir / f"{prefix}{n:05d}.wav", resample_poly(a, 160, self.rate // 100), 16000)
        return count


def voice(path: Path):
    """A generator (.pt, speaker mixing) or a Piper voice (.onnx)."""
    return OnnxVoice(path) if str(path).endswith(".onnx") else Generator(path)


class Generator(Voice):
    def __init__(self, model_path: Path):
        import torch
        self.torch = torch
        self.cfg = json.loads(Path(str(model_path) + ".json").read_text())
        self.model = torch.load(model_path, weights_only=False, map_location="cpu")
        self.model.eval()
        self.dev = torch.device("mps") if torch.backends.mps.is_available() else torch.device("cpu")
        self.model.to(self.dev)
        self.rate = self.cfg["audio"]["sample_rate"]
        self.speakers = self.cfg["num_speakers"]
        self.espeak = self.cfg.get("espeak", {}).get("voice", "en-us")

    def _batch(self, ids_batch, spk1, spk2, slerp_w, length_scale, noise_scale, noise_w):
        torch, m = self.torch, self.model
        from piper_train.vits import commons
        width = max(len(x) for x in ids_batch)
        x = torch.LongTensor([x + [1] * (width - len(x)) for x in ids_batch]).to(self.dev)
        x_len = torch.LongTensor([len(i) for i in ids_batch]).to(self.dev)
        with torch.no_grad():
            x, m_p, logs_p, x_mask = m.enc_p(x, x_len)
            g = _slerp(m.emb_g(torch.LongTensor(spk1).to(self.dev)), m.emb_g(torch.LongTensor(spk2).to(self.dev)), slerp_w).unsqueeze(-1)
            logw = m.dp(x, x_mask, g=g, reverse=True, noise_scale=noise_w) if m.use_sdp else m.dp(x, x_mask, g=g)
            w = torch.ceil(torch.exp(logw) * x_mask * length_scale)
            y_len = torch.clamp_min(torch.sum(w, [1, 2]), 1).long()
            y_mask = torch.unsqueeze(commons.sequence_mask(y_len, int(y_len.max().item())), 1).type_as(x_mask)
            attn = commons.generate_path(w, torch.unsqueeze(x_mask, 2) * torch.unsqueeze(y_mask, -1))
            m_p = torch.matmul(attn.squeeze(1), m_p.transpose(1, 2)).transpose(1, 2)
            logs_p = torch.matmul(attn.squeeze(1), logs_p.transpose(1, 2)).transpose(1, 2)
            z = m.flow(m_p + torch.randn_like(m_p) * torch.exp(logs_p) * noise_scale, y_mask, g=g, reverse=True)
            audio = m.dec(z * y_mask, g=g).cpu().numpy()
            ends = (w * 256).flatten(1).sum(1).cpu().numpy().astype(int)
        if self.dev.type == "mps":
            torch.mps.empty_cache()
        return [audio[i, 0, : ends[i]] for i in range(audio.shape[0])]

    def generate(self, ipa: list[str], out_dir: Path, count: int, part: str = "train", batch: int = 32, seed: int = 0,
                 prefix: str = "") -> int:
        """Writes `count` 16 kHz WAV files to out_dir, cycling through the IPA strings, random speaker pairs and settings."""
        out_dir.mkdir(parents=True, exist_ok=True)
        rng = random.Random(seed)
        self.torch.manual_seed(seed)
        speakers = self.speaker_ids(part)
        id_map = self.cfg["phoneme_id_map"]
        texts = itertools.cycle([phoneme_ids(p, id_map) for p in ipa])
        n = 0
        while n < count:
            k = min(batch, count - n)
            ids = [next(texts) for _ in range(k)]
            # Sort by length inside the batch so padding stays small.
            spk1 = [rng.choice(speakers) for _ in range(k)]
            spk2 = [rng.choice(speakers) for _ in range(k)]
            clips = self._batch(ids, spk1, spk2, rng.uniform(0.2, 0.8), rng.uniform(*LENGTH), rng.uniform(*NOISE), rng.uniform(*NOISE_W))
            for a in clips:
                write_wav(out_dir / f"{prefix}{n:05d}.wav", resample_poly(a, 160, self.rate // 100), 16000)
                n += 1
        return n


def write_wav(path: Path, audio: np.ndarray, rate: int, peak: float = 0.9):
    """Float audio, peak-normalised (random gain comes later in the augmentation), as PCM16."""
    a = np.asarray(audio, dtype=np.float32)
    m = float(np.max(np.abs(a))) if a.size else 0.0
    if m > 1e-4:
        a = a * (peak / m)
    pcm = np.clip(a * 32767, -32768, 32767).astype(np.int16)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate); w.writeframes(pcm.tobytes())


# --- negatives close to the wake word ---------------------------------------------------------------------------
VOWELS = set("aeiouyɑɐɒæɛɜəɪɔʊʏøœɤʌɯ")
SWAP_C = {"k": "tgp", "t": "kdp", "p": "tbk", "g": "kd", "d": "tg", "b": "pd", "m": "nŋ", "n": "mŋ", "l": "rʁ", "r": "lʁ",
          "ʁ": "rl", "s": "zʃf", "z": "sʒ", "ʃ": "sç", "f": "sv", "v": "fw", "h": "", "j": "lʒ", "ç": "ʃx", "x": "ç", "ŋ": "n"}
SWAP_V = {"i": "eɪy", "ɪ": "iɛ", "e": "iɛa", "ɛ": "ea", "a": "ɛɔo", "ɑ": "aɔ", "o": "uɔa", "ɔ": "oa", "u": "oʊ", "ʊ": "uɔ",
          "y": "iʏ", "ʏ": "yɪ", "ø": "eœ", "œ": "øɛ", "ə": "ɛa", "ɐ": "aə"}


# Sounds a listener does not tell apart in a name (and the device should not either): open vowels, the r sounds, the
# lax and tense vowels, German and English "o" in Nova, IPA and ASCII g.
SAME = {"ɑ": "a", "ɐ": "a", "ə": "a", "ʁ": "r", "ɾ": "r", "ɹ": "r", "ɪ": "i", "ɔ": "o", "ʊ": "u", "ɛ": "e", "ʏ": "y",
        "œ": "ø", "ɡ": "g", "ŋ": "n"}


def heard(ipa: str) -> str:
    """What a listener would recognise of an IPA string: stress, length and glottal stops gone, sounds that are the
    same to the ear merged, doubled sounds and diphthong glides collapsed."""
    s = unicodedata.normalize("NFC", ipa)
    s = "".join(SAME.get(c, c) for c in s if c not in "ˈˌːʔ ")
    s = s.replace("ou", "o").replace("ei", "e")
    return re.sub(r"(.)\1+", r"\1", s)


def near_misses(ipa: str, n: int, seed: int = 1) -> list[str]:
    """IPA strings that sound like the wake word but are not it: one or two sounds swapped, dropped or added, the first
    or the second half alone. A variant that a listener would still hear as the name (only stress, length, an r or an
    open vowel changed, a sound doubled) or that contains the whole name (said before or inside another word, which
    should wake the device) is no near miss and is left out: training against it would teach the model to ignore the
    name itself."""
    rng = random.Random(seed)
    chars = [c for c in unicodedata.normalize("NFC", ipa)]
    core = [i for i, c in enumerate(chars) if c not in "ˈˌː "]
    name = heard(ipa)
    out: set[str] = set()
    def keep(s: str):
        h = heard(s)
        if len(h) >= 2 and name not in h:
            out.add(s)
    half = len(chars) // 2
    for s in ("".join(chars[:max(2, half)]), "".join(chars[half:])):
        keep(s)
    tries = 0
    while len(out) < n and tries < n * 200:
        tries += 1
        c = list(chars)
        for _ in range(rng.choice((1, 1, 2))):
            i = rng.choice(core)
            ch = c[i]
            swap = SWAP_V.get(ch) if ch in VOWELS else SWAP_C.get(ch, "")
            op = rng.random()
            if op < 0.6 and swap:
                c[i] = rng.choice(swap)
            elif op < 0.8 and len(core) > 3:
                c[i] = ""
            else:
                c.insert(i, rng.choice("tkmnslrəa"))
        keep("".join(c))
    return sorted(out) if len(out) <= n else rng.sample(sorted(out), n)


def sentences(words: list[str], n: int, seed: int = 2, min_len: int = 3, max_len: int = 12) -> list[str]:
    """Random word sequences: not grammar, but speech with the rhythm and sounds of the language."""
    rng = random.Random(seed)
    return [" ".join(rng.choice(words) for _ in range(rng.randint(min_len, max_len))) for _ in range(n)]


if __name__ == "__main__":
    import argparse
    ap = argparse.ArgumentParser(description="Speak a word with many synthetic voices (16 kHz WAV files)")
    ap.add_argument("text"); ap.add_argument("--model", required=True); ap.add_argument("--lang", default="de")
    ap.add_argument("--ipa", action="store_true", help="text is IPA already"); ap.add_argument("--count", type=int, default=10)
    ap.add_argument("--out", required=True); ap.add_argument("--part", default="train")
    a = ap.parse_args()
    ipa = a.text if a.ipa else phonemize([a.text], a.lang)[0]
    print("ipa:", ipa)
    Generator(Path(a.model)).generate([ipa], Path(a.out), a.count, a.part, batch=min(32, a.count))
