// Duplicate wakes: two devices that hear the same person both start a turn. The household keeps one of them, the one
// that heard the person best, and the other goes back to idle without a word. Two people who ask different things at
// the same time in two rooms are both answered.
//
// A turn counts as the same question as another device's when both started within windowMs of each other (a
// wake-word turn at its wake event, others when speech started), they woke the same bot, and their transcripts are
// nearly the same (normalised text, small edit distance).
// Which one heard it best: with the device's pre-roll (protocol 3), the clarity of the wake word (clarity(): how far
// it stood above that device's background), known before any transcript, as Home Assistant's Voice Support decides
// (voice/arbitration.py, Apache-2.0; written anew); without it, the louder question. A clearer device does not wait for the others: it answers
// as soon as its transcript is in, and a less clear device with the same question loses when its own transcript
// arrives. A device that may be beaten (a rival heard the wake word more clearly, or one of them has no clarity) waits
// for rivals: while their transcription runs, and while they still capture, at most END_SLACK_MS past its own end of
// speech (the same question ends at about the same time on both devices), never longer than MAX_WAIT_MS. A turn that
// has already won keeps its answer: a later duplicate loses.
// Clarity (clarity()): the 90th percentile of the wake word's 20 ms frame levels minus the 10th, in dB, measured on the
// pre-roll up to the detection. Pure bookkeeping, no I/O; nothing said is kept beyond the claim.
import { frameLevels } from "./logic.ts";

export const END_SLACK_MS = 600;
export const MAX_WAIT_MS = 3000;
const KEEP_MS = 15_000;                   // how long a decided turn is remembered for later duplicates

export type Claim = { dev: string; start: number; end: number; text: string; db: number; clarity: number | null; bot: string;
                      state: "capture" | "stt" | "pending" | "won" | "lost" | "gone"; done?: (keep: boolean) => void; timer?: ReturnType<typeof setTimeout> };

// Lower case, letters and digits only, single spaces.
export function normalize(text: string): string {
  return text.toLowerCase().normalize("NFC").replace(/[^\p{L}\p{N}]+/gu, " ").trim();
}
function percentile(sorted: number[], p: number): number {
  const at = (sorted.length - 1) * p / 100, lo = Math.floor(at), hi = Math.ceil(at);
  return sorted[lo] + (sorted[hi] - sorted[lo]) * (at - lo);
}
// How far the wake word stands above the background, in dB; null for less than 200 ms of audio.
export function clarity(pcm: Uint8Array): number | null {
  const db = frameLevels(pcm).sort((a, b) => a - b);
  return db.length < 10 ? null : percentile(db, 90) - percentile(db, 10);
}
export function editDistance(a: string, b: string): number {
  if (a === b) return 0;
  const x = [...a], y = [...b];
  let prev = Array.from({ length: y.length + 1 }, (_, j) => j);
  for (let i = 1; i <= x.length; i++) {
    const cur = [i];
    for (let j = 1; j <= y.length; j++) cur[j] = Math.min(prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (x[i - 1] === y[j - 1] ? 0 : 1));
    prev = cur;
  }
  return prev[y.length];
}
// Nearly the same words: at most a quarter of the longer text differs (at least two characters' slack).
export function sameQuestion(a: string, b: string): boolean {
  const na = normalize(a), nb = normalize(b);
  if (!na || !nb) return false;
  return editDistance(na, nb) <= Math.max(2, Math.floor(0.25 * Math.max([...na].length, [...nb].length)));
}

export class WakeArbiter {
  private claims: Claim[] = [];
  private windowMs: number;
  private log: (ev: object) => void;
  constructor(windowMs: number, log: (ev: object) => void = () => {}) { this.windowMs = windowMs; this.log = log; }
  get enabled() { return this.windowMs > 0; }

  // A device's turn heard speech start. at: when the turn started (its wake event, else now); clarity: how clearly its
  // wake word was heard (null without a pre-roll); bot: the bot it woke ("" for the default).
  begin(dev: string, at = Date.now(), clarity: number | null = null, bot = ""): Claim {
    this.claims = this.claims.filter(c => at - c.start < KEEP_MS || c.state === "pending");
    const c: Claim = { dev, start: at, end: 0, text: "", db: -100, clarity, bot, state: "capture" };
    this.claims.push(c);
    return c;
  }
  // Its speech ended; the transcription runs.
  ended(c: Claim, at = Date.now()) { if (c.state === "capture") { c.state = "stt"; c.end = at; this.settle(); } }
  // The turn is over or was dropped before a transcript (no speech, a tap, Hex failed): no longer a rival.
  gone(c: Claim) {
    if (c.state === "pending") this.decide(c, true);
    if (c.state !== "won" && c.state !== "lost") c.state = "gone";
    this.settle();
  }
  // Resolves true when this turn should be answered, false when another device answers the same question.
  claim(c: Claim, text: string, db: number, at = Date.now()): Promise<boolean> {
    if (!this.enabled || c.state === "gone") return Promise.resolve(true);
    if (!c.end) c.end = at;
    c.text = text; c.db = db; c.state = "pending";
    const p = new Promise<boolean>(res => { c.done = res; });
    c.timer = setTimeout(() => { if (c.state === "pending") { this.decide(c, true); this.settle(); } }, MAX_WAIT_MS);
    this.settle();
    return p;
  }

  private decide(c: Claim, keep: boolean, winner?: Claim) {
    if (c.state !== "pending") return;
    c.state = keep ? "won" : "lost";
    if (c.timer) clearTimeout(c.timer);
    if (!keep) this.log({ ev: "duplicate_wake", dropped: c.dev, kept: winner?.dev ?? null, db: Math.round(c.db), kept_db: winner ? Math.round(winner.db) : null,
                          ...(c.clarity !== null && winner?.clarity != null ? { clarity: round1(c.clarity), kept_clarity: round1(winner.clarity) } : {}) });
    c.done?.(keep); c.done = undefined;
  }
  // The clearer wake word wins when both have one, else the louder question; on a tie the one that started first, then
  // the device id.
  private static beats(a: Claim, b: Claim): boolean {
    if (a.clarity !== null && b.clarity !== null && a.clarity !== b.clarity) return a.clarity > b.clarity;
    return a.db !== b.db ? a.db > b.db : a.start !== b.start ? a.start < b.start : a.dev < b.dev;
  }
  // a heard the wake word more clearly than b: b cannot take the turn from a, so a need not wait for b.
  private static clearer(a: Claim, b: Claim): boolean {
    return a.clarity !== null && b.clarity !== null && (a.clarity !== b.clarity ? a.clarity > b.clarity : a.start !== b.start ? a.start < b.start : a.dev < b.dev);
  }
  // Decides every pending claim that can be decided now; sets a timer for the ones waiting on a device still capturing.
  private settle() {
    for (let changed = true; changed;) {
      changed = false;
      const now = Date.now();
      for (const c of this.claims) {
        if (c.state !== "pending") continue;
        let wait = false, wakeAt = 0;
        for (const p of this.claims) {
          if (p === c || p.dev === c.dev || Math.abs(p.start - c.start) > this.windowMs || (p.bot && c.bot && p.bot !== c.bot)) continue;
          if (p.state === "won" && sameQuestion(c.text, p.text)) { this.decide(c, false, p); changed = true; break; }
          if (p.state === "pending" && sameQuestion(c.text, p.text)) {
            const [win, lose] = WakeArbiter.beats(c, p) ? [c, p] : [p, c];
            this.decide(lose, false, win); changed = true; break;
          }
          if (WakeArbiter.clearer(c, p)) continue;
          if (p.state === "stt") wait = true;
          if (p.state === "capture") {
            const until = c.end + END_SLACK_MS;
            if (now < until) { wait = true; wakeAt = Math.max(wakeAt, until); }
          }
        }
        if (c.state !== "pending") continue;
        if (!wait) { this.decide(c, true); changed = true; }
        else if (wakeAt) setTimeout(() => this.settle(), wakeAt - now + 1);
      }
    }
  }
}

const round1 = (x: number) => Math.round(x * 10) / 10;
