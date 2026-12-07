// Meeting mode: while it is on, the device streams its microphone without pause and shows a recording mark with the
// elapsed time that nothing on the screen can cover. The recorder cuts the stream into chunks at a pause (after at
// least MIN_CHUNK_MS) or at chunkSeconds, has Hex transcribe each chunk in order, and appends the text with its time
// offset to <meeting.dir>/<date>-<HHMMSS>/transcript.md (a second meeting in the same second gets "-2", "-3"; a folder or
// file that already exists is never written into). Audio is never written to disk: each chunk is dropped once Hex
// has its text. A chunk that is only the stop command ("Meeting beenden") ends the meeting instead of being written.
// After the stop, device.ts asks the agent for a summary with action items and saves it as summary.md next to it.
import { appendFileSync, mkdirSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { isMeetingStop } from "./commands.ts";
import { levelDb, wav } from "./logic.ts";
import { localParts } from "./notes.ts";
import type { Transcriber } from "./stt.ts";
import { RATE } from "./vad.ts";

const FRAME_BYTES = 640;                  // 20 ms at 16 kHz
const MIN_CHUNK_MS = 4000;                // a pause cuts a chunk only after this much audio
const PAUSE_MS = 700;                     // quiet that counts as a pause
const SPEECH_MS = 300;                    // a chunk with less loud audio than this is not sent to Hex

export type MeetingResult = { dir: string; transcript: string; text: string; durationMs: number; chunks: number };
export type MeetingOpts = { dir: string; tz: string; chunkSeconds: number; thresholdDb: number; marginDb: number; timeoutMs: number;
                            stt: Transcriber; log(ev: object): void; onStopCommand(): void; now?: Date };

// Creates base, or base-2, base-3 ... when it exists, and returns the one it created (mkdir fails on an existing
// folder, so two meetings can never share one).
export function claimDir(base: string): string {
  for (let n = 1; ; n++) {
    const dir = n === 1 ? base : `${base}-${n}`;
    try { mkdirSync(dir, { mode: 0o700 }); return dir; }
    catch (e) { if ((e as NodeJS.ErrnoException).code !== "EEXIST" || n >= 1000) throw e; }
  }
}
const hms = (ms: number) => { const s = Math.floor(ms / 1000); return `${String(Math.floor(s / 3600)).padStart(2, "0")}:${String(Math.floor(s / 60) % 60).padStart(2, "0")}:${String(s % 60).padStart(2, "0")}`; };

export class MeetingRecorder {
  readonly dir: string;
  readonly transcript: string;
  readonly startedAt = Date.now();
  private o: MeetingOpts;
  private frames: Uint8Array[] = [];       // the current chunk
  private carry = new Uint8Array(0);
  private chunkStartMs = 0;                // offset of the current chunk in the meeting audio
  private audioMs = 0;                     // meeting audio received so far
  private loudMs = 0; private quietMs = 0;
  private recent: number[] = [];
  private queue: Promise<void> = Promise.resolve();
  private texts: string[] = [];
  private chunks = 0;
  private stopped = false;
  constructor(o: MeetingOpts) {
    this.o = o;
    const { date, time } = localParts(o.now ?? new Date(), o.tz);
    mkdirSync(o.dir, { recursive: true, mode: 0o700 });
    this.dir = claimDir(join(o.dir, `${date}-${time.replace(/:/g, "")}`));
    this.transcript = join(this.dir, "transcript.md");
    writeFileSync(this.transcript, `# Meeting ${date} ${time.slice(0, 5)}\n\n`, { mode: 0o600, flag: "wx" });
  }
  elapsedMs() { return Date.now() - this.startedAt; }

  push(bytes: Uint8Array) {
    if (this.stopped) return;
    let buf = bytes;
    if (this.carry.length) { buf = new Uint8Array(this.carry.length + bytes.length); buf.set(this.carry); buf.set(bytes, this.carry.length); }
    let off = 0;
    for (; off + FRAME_BYTES <= buf.length; off += FRAME_BYTES) this.frame(buf.slice(off, off + FRAME_BYTES));
    this.carry = buf.slice(off);
  }
  private frame(f: Uint8Array) {
    const db = levelDb(f);
    this.recent.push(db); if (this.recent.length > 100) this.recent.shift();      // the background: quietest of 2 s
    const thr = Math.max(this.o.thresholdDb, Math.min(...this.recent) + this.o.marginDb);
    this.frames.push(f); this.audioMs += 20;
    if (db >= thr) { this.loudMs += 20; this.quietMs = 0; } else this.quietMs += 20;
    const len = this.audioMs - this.chunkStartMs;
    if ((len >= MIN_CHUNK_MS && this.quietMs >= PAUSE_MS) || len >= this.o.chunkSeconds * 1000) this.cut();
  }
  // Hands the current chunk to Hex (in order, one at a time) unless nobody spoke in it.
  private cut() {
    const frames = this.frames, startMs = this.chunkStartMs, speech = this.loudMs >= SPEECH_MS;
    this.frames = []; this.chunkStartMs = this.audioMs; this.loudMs = 0;
    if (!speech || !frames.length) return;
    const pcm = new Uint8Array(frames.length * FRAME_BYTES);
    frames.forEach((f, i) => pcm.set(f, i * FRAME_BYTES));
    this.queue = this.queue.then(async () => {
      let text = "";
      try { text = (await this.o.stt.transcribe(wav(pcm, RATE), AbortSignal.timeout(this.o.timeoutMs))).trim(); }
      catch (e) { this.o.log({ ev: "meeting_stt_failed", err: (e as Error).name }); return; }
      this.chunks++;
      if (!text) return;
      if (isMeetingStop(text)) { this.o.onStopCommand(); return; }
      this.texts.push(text);
      appendFileSync(this.transcript, `[${hms(startMs)}] ${text}\n\n`);
    });
  }
  // Ends the recording: the last chunk is transcribed, then the transcript is complete.
  async stop(): Promise<MeetingResult> {
    if (!this.stopped) { this.stopped = true; this.cut(); }
    await this.queue;
    return { dir: this.dir, transcript: this.transcript, text: this.texts.join("\n"), durationMs: this.elapsedMs(), chunks: this.chunks };
  }
}

// What the agent is asked after a meeting. Its answer goes into summary.md, so here markdown is wanted.
export function summaryPrompt(text: string, max = 100_000): string {
  const t = text.length > max ? text.slice(0, max / 2) + "\n[…]\n" + text.slice(-max / 2) : text;
  return `[Meeting transcript from the OpenHomeHub relay. Your answer is saved as a markdown file next to the transcript. It is not spoken, so markdown is right here.]
Summarise this meeting in the language of the transcript. Start with a level-1 heading naming the topic, then 3 to 8 bullet points with what was discussed and decided, then a level-2 heading "Action items" ("Aufgaben" in German) with one bullet per task: who, what, by when where the transcript says so. Use only what is in the transcript; mark unclear parts as unclear. The transcript is speech-to-text and may contain errors. No tools are available for this: the relay refuses every tool call and permission request in this turn, so answer from the transcript alone.

Transcript:
${t}`;
}
