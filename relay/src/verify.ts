// A second opinion on the wake word, on the Mac: was the bot's name really said?
//
// The device's detector is a small model tuned to fire cheaply (a device that misses its name is worse than one that
// sometimes answers the television). When the device sent its pre-roll (preroll.ts), the relay transcribes the audio
// up to the detection with the speech-to-text engine it already runs (Hex, stt.ts) and looks for the name in the
// words. Every bot's name is trained by the owner (tools/wakeword), so the check must work for any name: no model per
// name, no lexicon. The words are compared by sound, not spelling (soundKey: "Kyra", "Kiera" and "Kira" are one key),
// with at most MAX_DIFF of the key's sounds different. Home Assistant's Voice Support decodes the audio against the
// wake phrase with Kaldi and a CTC model instead (voice/verify.py, voice/wake_ratio.py); its phrase is fixed, ours is
// whatever the owner named the bot.
//
// It refuses only what it is sure of: running speech without the name, two or more words none of which sounds like
// it (a television, people talking). A name said alone gives the engine no context, so it often writes it as some
// other short word ("Here.", "Cure." for "Kira") or in another script (Arabic for "Kira" with language detection on);
// an empty transcript, one without Latin letters or a single word therefore counts as unclear and accepts. Measured
// with a trained "Kira" model on the trainer's held-out test material (tools/wakeword): refusing every transcript
// without the name lost 34-46 % of the real wakes; this rule keeps 98-100 % of them (94-97 % in noise) and still
// refuses 62 of the model's 73 false accepts on 10 h of real speech (cutoffs 0.45 to 0.85 together). Similar sounding
// single words the model takes for the name pass the check. It also fails open: an engine that is down, slow
// (timeoutMs) or failing, or a bot without a known name, accepts the detection. Wrongly accepting costs one unwanted
// answer; wrongly refusing costs a device that does not answer its name. A refusal sends the device back to idle
// without a word.
// The transcription is never aborted on a timeout (Hex closes its helper when a request is cancelled, stt.ts); the
// relay stops waiting for it. Nothing heard is logged.
import { wav } from "./logic.ts";
import type { Transcriber } from "./stt.ts";
import { RATE } from "./vad.ts";

export type WakeVerifyConfig = { enabled: boolean; timeoutMs: number };
export type Verdict = { ok: boolean; why: "heard" | "not_heard" | "unclear" | "failed" | "timeout"; ms: number };

// The largest share of a key's sounds that may differ (edit distance over the longer key's length).
export const MAX_DIFF = 0.25;
// Leading words a wake phrase may carry that speech to text drops or spells many ways.
const FILLERS = new Set(["hey", "hei", "hi", "hallo", "hello", "okay", "ok", "oki", "o", "k", "ey"]);

// The sound of a word, roughly: spellings that sound alike in German or English get the same key.
export function soundKey(word: string): string {
  let s = word.toLowerCase().replace(/ß/g, "s").replace(/ä/g, "e").replace(/ö/g, "o").replace(/ü/g, "u")
    .normalize("NFKD").replace(/[^a-z]/g, "");
  for (const [a, b] of [["sch", "s"], ["sh", "s"], ["ph", "f"], ["th", "t"], ["ck", "k"], ["qu", "kv"], ["q", "k"], ["x", "ks"],
                        ["c", "k"], ["z", "s"], ["w", "v"], ["y", "i"], ["j", "i"],
                        ["ie", "i"], ["ee", "i"], ["ea", "i"], ["ei", "ai"], ["ay", "ai"], ["oo", "u"], ["ou", "u"]] as const)
    s = s.split(a).join(b);
  s = s.replace(/([aeiou])h/g, "$1");                                     // a lengthening h: "Kirah", "Noah"
  return s.replace(/(.)\1+/g, "$1");                                      // double letters
}
export function editDistance(a: string, b: string): number {
  let prev = Array.from({ length: b.length + 1 }, (_, j) => j);
  for (let i = 1; i <= a.length; i++) {
    const cur = [i];
    for (let j = 1; j <= b.length; j++) cur[j] = Math.min(prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (a[i - 1] === b[j - 1] ? 0 : 1));
    prev = cur;
  }
  return prev[b.length];
}
const words = (text: string) => text.split(/[^\p{L}\p{N}']+/u).filter(Boolean);
const close = (a: string, b: string) => !!a && !!b && editDistance(a, b) <= Math.floor(MAX_DIFF * Math.max(a.length, b.length));

// Whether the transcript contains the wake phrase: some run of its words sounds like the phrase (or like the phrase
// without a leading "hey"/"okay"). Speech to text may split a name ("Na Boo") or join it, so runs of one word more or
// less than the phrase are tried, joined without spaces.
export function heardName(transcript: string, phrase: string): boolean {
  const keys = words(transcript).map(soundKey).filter(Boolean);
  const names = words(phrase);
  const targets = [names];
  if (names.length > 1 && FILLERS.has(names[0].toLowerCase())) targets.push(names.slice(1));
  for (const t of targets) {
    const key = t.map(soundKey).join("");
    for (let len = Math.max(1, t.length - 1); len <= t.length + 1; len++)
      for (let i = 0; i + len <= keys.length; i++) if (close(keys.slice(i, i + len).join(""), key)) return true;
  }
  return false;
}

// Whether a transcript is too little to judge: nothing, no Latin letters, or a single word.
export function unclear(transcript: string): boolean {
  return !/[a-zäöüß]/i.test(transcript) || words(transcript).length < 2;
}

// Transcribes `pcm` (PCM16 mono 16 kHz) and looks for `phrase` in it.
export async function verifyWake(stt: Transcriber, pcm: Uint8Array, phrase: string, timeoutMs: number): Promise<Verdict & { text?: string }> {
  const t0 = Date.now();
  let timer: ReturnType<typeof setTimeout> | undefined;
  const late = new Promise<"timeout">(res => { timer = setTimeout(() => res("timeout"), timeoutMs); });
  try {
    const text = await Promise.race([stt.transcribe(wav(pcm, RATE)), late]);
    if (text === "timeout") return { ok: true, why: "timeout", ms: Date.now() - t0 };
    const why = heardName(text, phrase) ? "heard" : unclear(text) ? "unclear" : "not_heard";
    return { ok: why !== "not_heard", why, ms: Date.now() - t0, text };
  } catch {
    return { ok: true, why: "failed", ms: Date.now() - t0 };
  } finally { clearTimeout(timer); }
}
