// End-of-speech detection for one turn of mic audio (PCM16 LE mono 16 kHz from the device).
//
// Two detectors share one interface (Detector): the model-based one in smartturn.ts (Silero VAD marks speech, Smart
// Turn decides from the voice whether a pause ends the turn), and the energy detector here, which is the fallback when
// the models are missing, fail to load or fail during a turn, and runs alone with vad.engine "energy".
//
// The energy detector cuts the stream into 20 ms frames and compares each frame's level with a threshold: the louder
// of a fixed floor (thresholdDb) and the background plus marginDb. The background is the quietest frame of the last
// two seconds ("minimum statistics"), so a steady fan or hum is learned within two seconds while the short dips
// between words keep it low during speech. Speech starts after minSpeechMs of loud frames in a row, and the turn ends
// after endSilenceMs of quiet frames once speech has started, after maxTurnSeconds in any case, or with "no_speech"
// when nobody spoke within noSpeechSeconds. A turn that starts with the device's pre-roll learns its background from
// the wake word's audio first (warm), so its threshold is right from the first frame.
import { frameLevels, levelDb } from "./logic.ts";

export type VadConfig = {
  engine: "auto" | "energy";          // auto: Silero + Smart Turn when the models load, else energy
  endSilenceMs: number; maxTurnSeconds: number; noSpeechSeconds: number; minSpeechMs: number; thresholdDb: number; marginDb: number;
  speechThreshold: number;            // Silero probability at or above which a chunk is speech
  silenceThreshold: number;           // Silero probability below which a chunk is a pause (in between: no change)
  pauseMs: number;                    // pause after which Smart Turn is asked whether the turn is complete
  maxPauseMs: number;                 // pause that ends the turn when Smart Turn said it was not complete
  turnThreshold: number;              // Smart Turn probability at or above which the turn is complete
};
export type VadEvent = "speech_start" | "end" | "max_length" | "no_speech" | null;
// How a turn ended: Smart Turn said complete, the long pause ran out, the energy detector's silence, or the limits.
export type EndBy = "smart_turn" | "pause_cap" | "silence" | "max_length" | "no_speech";

// What device.ts uses. Events also go to the callback given at construction: synchronously from push() for the
// energy detector, a few milliseconds later for the model-based one.
export interface Detector {
  push(bytes: Uint8Array): void;
  readonly speaking: boolean;
  readonly done: VadEvent;
  readonly by: EndBy | null;
  readonly engine: "smart" | "energy";
  readonly audioMs: number;           // audio processed so far (where a decision fell, in audio time)
  // The audio before the command (the wake word, from the device's pre-roll, preroll.ts), before any push: it counts
  // for nothing but the background level (and Silero's state, smartturn.ts). gain: what the model-based detector's copy
  // of the command is multiplied by.
  warm?(pcm: Uint8Array, gain: number): void;
}
export type OnVadEvent = (ev: Exclude<VadEvent, null>) => void;

export const RATE = 16000;
const FRAME_MS = 20, FRAME_BYTES = RATE / 1000 * FRAME_MS * 2;   // 640 bytes
export const HYSTERESIS_DB = 3;                                    // trailing words don't flicker between loud and quiet

// The model-based detector's gain (Detector.warm) raises the wake word's loudest 32 ms to VAD_LEVEL_DB (never lowers
// it, at most MAX_GAIN): Silero misses speech far below full scale, and a quiet voice or a child across the room
// arrives there (Home Assistant's Voice Support levels its detector input the same way, voice/vad.py, Apache-2.0;
// written anew). Only the detector's copy is raised; speech to text gets the audio as it came.
export const VAD_LEVEL_DB = -30;
export const MAX_GAIN = 16;
// What the end-of-speech detector's copy of the command is multiplied by: 1 to MAX_GAIN.
export function vadGain(wake: Uint8Array): number {
  const levels = frameLevels(wake, 512);
  if (!levels.length) return 1;
  const loudest = Math.max(...levels);
  return Math.min(MAX_GAIN, Math.max(1, 10 ** ((VAD_LEVEL_DB - loudest) / 20)));
}

// The background level: the quietest of the last `frames` levels (dBFS).
export class NoiseFloor {
  private recent: number[] = [];
  private frames: number;
  constructor(frames: number) { this.frames = frames; }
  push(db: number) { this.recent.push(db); if (this.recent.length > this.frames) this.recent.shift(); }
  floor(): number { return this.recent.length ? Math.min(...this.recent) : -100; }
  threshold(cfg: Pick<VadConfig, "thresholdDb" | "marginDb">): number { return Math.max(cfg.thresholdDb, this.floor() + cfg.marginDb); }
}

export class Endpointer implements Detector {
  private carry = new Uint8Array(0);
  private ms = 0;                     // audio seen so far
  private loudMs = 0;                 // loud frames in a row
  private quietMs = 0;                // quiet frames in a row after speech started
  private bg = new NoiseFloor(2000 / FRAME_MS);
  speaking = false;                   // speech has started
  done: VadEvent = null;
  by: EndBy | null = null;
  readonly engine = "energy" as const;
  private cfg: VadConfig;
  private onEvent?: OnVadEvent;
  constructor(cfg: VadConfig, onEvent?: OnVadEvent) { this.cfg = cfg; this.onEvent = onEvent; }

  get audioMs(): number { return this.ms; }
  floor(): number { return this.bg.floor(); }
  warm(pcm: Uint8Array): void {
    for (let off = pcm.length % FRAME_BYTES; off + FRAME_BYTES <= pcm.length; off += FRAME_BYTES) this.bg.push(levelDb(pcm.subarray(off, off + FRAME_BYTES)));
  }
  threshold(): number { return this.bg.threshold(this.cfg); }

  // Feeds mic bytes; returns the first event they cause (speech_start, or one of the end reasons), else null.
  push(bytes: Uint8Array): VadEvent {
    if (this.done) return null;
    let buf = bytes;
    if (this.carry.length) { buf = new Uint8Array(this.carry.length + bytes.length); buf.set(this.carry); buf.set(bytes, this.carry.length); }
    let ev: VadEvent = null, off = 0;
    for (; off + FRAME_BYTES <= buf.length && !this.done; off += FRAME_BYTES) {
      const e = this.frame(levelDb(buf.subarray(off, off + FRAME_BYTES)));
      if (e) { if (!ev) ev = e; this.onEvent?.(e); }
    }
    this.carry = buf.slice(off);
    return ev;
  }

  private frame(db: number): VadEvent {
    this.ms += FRAME_MS;
    this.bg.push(db);
    const thr = this.threshold();
    if (!this.speaking) {
      this.loudMs = db >= thr ? this.loudMs + FRAME_MS : 0;
      if (this.loudMs >= this.cfg.minSpeechMs) { this.speaking = true; return "speech_start"; }
      if (this.ms >= this.cfg.noSpeechSeconds * 1000) return this.finish("no_speech", "no_speech");
    } else {
      this.quietMs = db < thr - HYSTERESIS_DB ? this.quietMs + FRAME_MS : 0;
      if (this.quietMs >= this.cfg.endSilenceMs) return this.finish("end", "silence");
    }
    if (this.ms >= this.cfg.maxTurnSeconds * 1000) return this.speaking ? this.finish("max_length", "max_length") : this.finish("no_speech", "no_speech");
    return null;
  }
  private finish(e: Exclude<VadEvent, null>, by: EndBy): VadEvent { this.done = e; this.by = by; return e; }
}
