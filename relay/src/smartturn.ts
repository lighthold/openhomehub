// End of speech with two models: Silero VAD marks speech, Pipecat's Smart Turn v3.2 decides whether a pause ends the
// turn (it listens to the intonation of the last 8 s, not to the words).
//
// The stream is cut into 32 ms chunks (512 samples, what Silero takes). Each chunk is
//   speech  when either detector hears it: Silero's probability is at least speechThreshold and the chunk stands
//           above the learned background (the background of the last 2 s plus marginDb), or the energy detector calls
//           it loud (above its threshold, vad.ts: the louder of thresholdDb and that background line) while Silero is
//           not sure it is silence (probability at least ENERGY_MIN_PROB),
//   pause   when neither does: the chunk is quiet for the energy detector, and Silero is below silenceThreshold or the
//           chunk is no louder than the background,
//   neither otherwise (in between: a pause that has begun goes on), or when there is no valid probability and the
//           chunk is not loud.
// Either detector, because each misses what the other hears: Home Assistant measured Silero hearing a child's clear
// commands as 0.3 s of speech, leaving the command unstarted for 15 s (Voice Support, voice/vad.py), and a quiet voice
// far below full scale is speech to Silero but under the energy detector's fixed floor. The background line is what
// keeps a steady hum from holding a turn open: Silero can score a hum as speech, but the hum is the learned background,
// so its chunks are neither above it nor loud (Home Assistant's Voice Support ran to its 15 s cap that way:
// https://github.com/OHF-Voice/app-voice-support/issues/11). ENERGY_MIN_PROB keeps loud sounds Silero is sure are not
// speech (a clatter, instrumental music) from counting.
// A probability that is not a number from 0 to 1 (a model that is still warming up and says -1, a NaN) does not count
// for Silero (Home Assistant counted microVAD's -1 as silence and cut commands short:
// https://github.com/home-assistant/core/pull/188872).
//
// A wake-word turn starts warm (warm(), from the device's pre-roll, preroll.ts): Silero hears the wake word first and
// both backgrounds learn from it, and the chunks of the first SETTLE_MS after it do not count for Silero (what it
// carries over from the wake word lasts about 0.15 s). Started cold right after the wake word, Silero scored a command
// said straight after it about 0.4, against 0.8 having heard the wake word (Voice Support's measurement). Silero hears
// the command raised by the wake word's gain (vad.ts vadGain); the energy detector, Smart Turn and speech to text
// hear it as it came.
//
// Speech starts after minSpeechMs of speech chunks, not counting pauses under 100 ms between them. After pauseMs of pause, Smart Turn gets the turn's audio: complete
// (probability >= turnThreshold) ends the turn at once; not complete keeps listening until speech comes back (and the
// next pause asks again) or the pause reaches maxPauseMs, so "Stell einen Wecker für … ähm … sieben" is not cut.
// maxTurnSeconds and noSpeechSeconds work as before. Everything counts audio time, not wall time.
//
// The energy detector runs alongside on the same audio. When a model call fails or times out, it decides the rest of
// the turn.
import type { TurnModel } from "./turnmodels.ts";
import { Endpointer, HYSTERESIS_DB, NoiseFloor, RATE, type Detector, type EndBy, type OnVadEvent, type VadConfig, type VadEvent } from "./vad.ts";

export const CHUNK = 512, CONTEXT = 64;
const CHUNK_MS = CHUNK / RATE * 1000;                // 32 ms
const STATE = 2 * 128;
// Before speech has started, pauses shorter than this do not reset the speech count: a short question spoken fast
// ("Wie spät ist es?") has dips of 30 to 90 ms between its syllables and never 200 ms of speech in a row.
const START_GAP_MS = 100;
export const ENERGY_MIN_PROB = 0.1;
const SETTLE_MS = 200;
type Chunk = { c: Float32Array; warm: boolean };

export class SmartEndpointer implements Detector {
  speaking = false;
  done: VadEvent = null;
  by: EndBy | null = null;
  readonly engine = "smart" as const;
  // For logs and tests: how long the pause was when the turn ended, and Smart Turn's answers in this turn.
  pauseAtEnd = 0;
  turnProbs: number[] = [];
  failed: string | null = null;

  private cfg: VadConfig;
  private model: TurnModel;
  private onEvent: OnVadEvent;
  private energy: Endpointer;                         // the fallback, fed the same audio
  private bg = new NoiseFloor(Math.round(2000 / CHUNK_MS));
  private carry = new Uint8Array(0);
  private queue: Chunk[] = [];                        // chunks waiting for the model
  private running = false;
  private audio: Float32Array;                        // the turn so far, for Smart Turn
  private audioLen = 0;
  private context = new Float32Array(CONTEXT);
  private state = new Float32Array(STATE);
  private ms = 0;
  private speechMs = 0;                               // speech before speech started (reset by a pause of START_GAP_MS)
  private gapMs = 0;                                  // pause since the last speech chunk, before speech started
  private pauseMs = 0;                                // pause since the last speech chunk
  private asked = false;                              // Smart Turn was asked in this pause
  private gain = 1;                                   // Silero's copy of the command is raised by this
  private settle = 0;                                 // chunks after a warm start that do not count for Silero

  constructor(cfg: VadConfig, model: TurnModel, onEvent: OnVadEvent) {
    this.cfg = cfg; this.model = model; this.onEvent = onEvent;
    this.energy = new Endpointer(cfg);
    this.audio = new Float32Array(Math.ceil((cfg.maxTurnSeconds + 1) * RATE));
  }

  get audioMs(): number { return this.failed ? this.energy.audioMs : this.ms; }

  warm(pcm: Uint8Array, gain: number): void {
    if (this.done || this.ms || this.queue.length) return;            // only before the first push
    this.gain = Math.max(1, gain);
    this.energy.warm(pcm);
    const v = new DataView(pcm.buffer, pcm.byteOffset, pcm.byteLength);
    for (let off = pcm.length % (CHUNK * 2); off + CHUNK * 2 <= pcm.length; off += CHUNK * 2) {
      const c = new Float32Array(CHUNK);
      for (let i = 0; i < CHUNK; i++) c[i] = v.getInt16(off + i * 2, true) / 32768;
      this.bg.push(chunkDb(c));
      this.queue.push({ c, warm: true });
    }
    if (this.queue.length) this.settle = Math.round(SETTLE_MS / CHUNK_MS);
    if (!this.running) void this.pump();
  }

  push(bytes: Uint8Array): void {
    if (this.done) return;
    this.energy.push(bytes);
    if (this.failed) { this.followEnergy(); return; }
    let buf = bytes;
    if (this.carry.length) { buf = new Uint8Array(this.carry.length + bytes.length); buf.set(this.carry); buf.set(bytes, this.carry.length); }
    const whole = buf.length - buf.length % (CHUNK * 2);
    const v = new DataView(buf.buffer, buf.byteOffset, whole);
    for (let off = 0; off < whole; off += CHUNK * 2) {
      const c = new Float32Array(CHUNK);
      for (let i = 0; i < CHUNK; i++) c[i] = v.getInt16(off + i * 2, true) / 32768;
      this.queue.push({ c, warm: false });
    }
    this.carry = buf.slice(whole);
    if (!this.running) void this.pump();
  }

  private async pump() {
    this.running = true;
    try {
      while (this.queue.length && !this.done && !this.failed) await this.chunk(this.queue.shift()!);
    } catch (e) {
      this.fail((e as Error).message);
    } finally { this.running = false; }
  }

  private async chunk({ c, warm }: Chunk) {
    if (!warm && this.audioLen + CHUNK <= this.audio.length) { this.audio.set(c, this.audioLen); this.audioLen += CHUNK; }
    const heard = this.gain === 1 ? c : c.map(x => Math.max(-1, Math.min(1, x * this.gain)));
    const input = new Float32Array(CONTEXT + CHUNK);
    input.set(this.context); input.set(heard, CONTEXT);
    this.context = heard.slice(CHUNK - CONTEXT);
    const r = await this.model.vad(input, this.state);
    if (this.done || this.failed) return;
    if (r.state?.length === STATE) this.state = new Float32Array(r.state);
    if (warm) return;
    this.ms += CHUNK_MS;

    const db = chunkDb(c);
    const above = this.bg.floor() + this.cfg.marginDb;               // over the learned background: never a steady hum
    this.bg.push(db);
    const thr = this.bg.threshold(this.cfg);
    const p = r.prob, valid = Number.isFinite(p) && p >= 0 && p <= 1 && this.settle === 0;
    if (this.settle > 0) this.settle--;
    const silero = valid && p >= this.cfg.speechThreshold && db >= above;
    const loud = db >= thr && (!valid || p >= ENERGY_MIN_PROB);
    const speech = silero || loud;
    const pause = valid && !speech && db < thr - HYSTERESIS_DB && (p < this.cfg.silenceThreshold || db < above - HYSTERESIS_DB);

    if (!this.speaking) {
      if (speech) { this.speechMs += CHUNK_MS; this.gapMs = 0; }
      else if (pause && (this.gapMs += CHUNK_MS) >= START_GAP_MS) this.speechMs = 0;
      if (this.speechMs >= this.cfg.minSpeechMs) { this.speaking = true; this.onEvent("speech_start"); }
      else if (this.ms >= this.cfg.noSpeechSeconds * 1000) return this.finish("no_speech", "no_speech");
    } else {
      if (speech) { this.pauseMs = 0; this.asked = false; }
      else if (pause || (valid && this.pauseMs > 0)) this.pauseMs += CHUNK_MS;
      if (this.pauseMs >= this.cfg.pauseMs && !this.asked) {
        this.asked = true;
        const prob = await this.model.turn(this.audio.subarray(0, this.audioLen));
        if (this.done || this.failed) return;
        this.turnProbs.push(prob);
        if (Number.isFinite(prob) && prob >= this.cfg.turnThreshold) return this.finish("end", "smart_turn");
      }
      if (this.pauseMs >= this.cfg.maxPauseMs) return this.finish("end", "pause_cap");
    }
    if (this.ms >= this.cfg.maxTurnSeconds * 1000) return this.speaking ? this.finish("max_length", "max_length") : this.finish("no_speech", "no_speech");
  }

  // A model failed: the energy detector, which has seen the whole turn, decides from here.
  private fail(why: string) {
    if (this.done) return;
    this.failed = why; this.queue = [];
    this.followEnergy();
  }
  private followEnergy() {
    if (this.done) return;
    if (this.energy.speaking && !this.speaking) { this.speaking = true; this.onEvent("speech_start"); }
    if (this.energy.done) this.finish(this.energy.done, this.energy.by ?? "silence");
  }
  private finish(e: Exclude<VadEvent, null>, by: EndBy) {
    this.done = e; this.by = by; this.pauseAtEnd = this.pauseMs; this.queue = [];
    this.onEvent(e);
  }
}

// A chunk's level in dBFS (-100 for silence).
function chunkDb(c: Float32Array): number {
  let sum = 0; for (let i = 0; i < c.length; i++) sum += c[i] * c[i];
  return sum > 0 ? Math.max(-100, 10 * Math.log10(sum / c.length)) : -100;
}
