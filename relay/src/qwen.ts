// The Qwen3-TTS engine: a pool of persistent helpers (qwend/qwend.py, one Qwen3-TTS model each on the GPU), spoken to
// over stdin/stdout like the macOS speech helper. A helper makes one sentence at a time and streams it back in pieces
// while it is being made, so the device hears the first words about 0.15 s after the sentence was sent.
//
// The relay keeps each helper's queue itself and sends a sentence only when the one before has ended: the first-chunk
// timeout (tts.ts) then counts from the moment the helper starts on it, not from when it was queued. A tap cancels the
// sentence in the helper ({"cancel": id}), which stops generating after its current piece. A helper that crashes is
// started again (its model loads and warms up in about 5 s, while the macOS voice speaks); three crashes within a minute
// and it is given up.
import { spawn, type ChildProcess } from "node:child_process";
import { envVar } from "./names.ts";
import { Lanes } from "./pool.ts";
import { RATE_NORMAL } from "./personal.ts";
import type { Lang, OnChunk, SpeakReq, StreamEngine } from "./tts.ts";

export type QwenJob = { text: string; lang: Lang; speaker: string; instruct: string };
type Pending = { id: number; job: QwenJob; onChunk: OnChunk; onStart(): void; resolve(): void; reject(e: unknown): void; cancelled: boolean; off(): void };

const START_TIMEOUT_MS = 180_000;          // loading 2 to 3 GB and the warm-up; the first start after boot reads from disk
const CANCEL_GRACE_MS = 10_000;            // a cancelled sentence must end this soon, or the helper is restarted

export class QwenHelper {
  private child: ChildProcess | null = null;
  private buf: Buffer = Buffer.alloc(0);
  private queue: Pending[] = [];
  private current: Pending | null = null;
  private nextId = 1;
  private exits: number[] = [];
  private starting: Promise<void> | null = null;
  private onReady: (() => void) | null = null;
  private cancelTimer: ReturnType<typeof setTimeout> | null = null;
  private closed = false;
  private command: string[];
  private log: (ev: object) => void;
  private startTimeoutMs: number;
  ready = false;
  failed = false;                          // crashed three times within a minute: given up
  constructor(command: string[], log: (ev: object) => void = () => {}, startTimeoutMs = START_TIMEOUT_MS) {
    this.command = command; this.log = log; this.startTimeoutMs = startTimeoutMs;
  }

  // Starts the helper; resolves once its model is loaded and warm (its ready frame), rejects when it exits first.
  start(): Promise<void> {
    if (this.ready) return Promise.resolve();
    if (this.starting) return this.starting;
    if (this.closed || this.failed) return Promise.reject(new Error("qwen helper given up"));
    const [cmd, ...args] = this.command;
    const child = spawn(cmd, args, { stdio: ["pipe", "pipe", envVar("DEBUG_TTS") ? "inherit" : "ignore"] });
    this.child = child; this.buf = Buffer.alloc(0);
    const t0 = Date.now();
    this.starting = new Promise<void>((resolve, reject) => {
      const timer = setTimeout(() => { reject(new Error("qwen helper did not start in time")); child.kill(); }, this.startTimeoutMs);
      this.onReady = () => { clearTimeout(timer); this.ready = true; this.starting = null; this.log({ ev: "qwen_ready", load_ms: Date.now() - t0 }); resolve(); this.pump(); };
      child.once("exit", code => { clearTimeout(timer); reject(new Error(`qwen helper exited ${code} while starting`)); });
      child.once("error", e => { clearTimeout(timer); reject(e); });
    });
    this.starting.catch(() => { this.starting = null; });
    child.stdout!.on("data", (d: Buffer) => this.onData(d));
    child.stdin!.on("error", () => {});
    child.on("error", e => this.gone(child, "error: " + e.message.slice(0, 80)));
    child.on("exit", code => this.gone(child, `exited ${code}`));
    return this.starting;
  }

  private gone(child: ChildProcess, why: string) {
    if (this.child !== child) return;
    this.child = null; this.ready = false; this.onReady = null;
    if (this.cancelTimer) { clearTimeout(this.cancelTimer); this.cancelTimer = null; }
    const err = new Error(`qwen helper ${why}`);
    for (const p of [...(this.current ? [this.current] : []), ...this.queue]) { p.off(); if (!p.cancelled) p.reject(err); }
    this.current = null; this.queue = [];
    if (this.closed) return;
    const now = Date.now();
    this.exits = [...this.exits.filter(t => now - t < 60_000), now];
    if (this.exits.length >= 3) this.failed = true;
    this.log({ ev: "qwen_exit", why, failed: this.failed });
    if (!this.failed) setTimeout(() => { if (!this.closed && !this.child) this.start().catch(() => {}); }, 1000).unref?.();
  }

  private onData(d: Buffer) {
    this.buf = this.buf.length ? Buffer.concat([this.buf, d]) : d;
    while (this.buf.length >= 8) {
      const id = this.buf.readUInt32LE(0), n = this.buf.readInt32LE(4);
      if (n > 0 && this.buf.length < 8 + n) return;
      const cur = this.current;
      if (id === 0 && n === 0) this.onReady?.();
      else if (cur && id === cur.id) {
        if (n > 0) { if (!cur.cancelled) cur.onChunk(new Uint8Array(this.buf.subarray(8, 8 + n))); }
        else {
          this.current = null; cur.off();
          if (this.cancelTimer) { clearTimeout(this.cancelTimer); this.cancelTimer = null; }
          if (!cur.cancelled) { if (n === 0) cur.resolve(); else cur.reject(new Error("qwen: the sentence failed")); }
          this.pump();
        }
      }
      this.buf = this.buf.subarray(8 + Math.max(0, n));
    }
  }

  private pump() {
    if (this.current || !this.ready || !this.child) return;
    const p = this.queue.shift();
    if (!p) return;
    this.current = p;
    p.onStart();
    this.child.stdin!.write(JSON.stringify({ id: p.id, ...p.job }) + "\n");
  }

  // Speaks one sentence; resolves at its end. Sentences run one after another, in the order they were given.
  stream(job: QwenJob, onChunk: OnChunk, onStart: () => void, signal?: AbortSignal): Promise<void> {
    if (signal?.aborted) return Promise.reject(signal.reason);
    if (!this.ready) return Promise.reject(new Error("qwen helper not ready"));
    const id = this.nextId; this.nextId = this.nextId % 0x7fffffff + 1;
    return new Promise<void>((resolve, reject) => {
      const onAbort = () => {
        if (p.cancelled) return;
        p.cancelled = true; reject(signal!.reason);
        if (this.current === p) {
          this.child?.stdin!.write(JSON.stringify({ cancel: id }) + "\n");
          // The helper stops after its current piece and ends the sentence; if it does not, it is stuck: restart it.
          this.cancelTimer ??= setTimeout(() => { this.cancelTimer = null; if (this.current === p) { this.log({ ev: "qwen_stuck" }); this.child?.kill(); } }, CANCEL_GRACE_MS);
        } else { this.queue = this.queue.filter(x => x !== p); p.off(); }
      };
      const p: Pending = { id, job, onChunk, onStart, resolve, reject, cancelled: false, off: () => signal?.removeEventListener("abort", onAbort) };
      signal?.addEventListener("abort", onAbort, { once: true });
      this.queue.push(p);
      this.pump();
    });
  }

  pid(): number | undefined { return this.child?.pid; }
  close() { this.closed = true; const c = this.child; this.child = null; this.ready = false; c?.stdin?.end(); c?.kill(); }
}

// The Qwen voice for every device: a device's sentences stay on one helper, another device's go to another one when
// there are several (tts.qwen.pool; pool.ts shared mode). The 1.7B model takes a speaking style: the speaking rate is
// passed as one ("Speak slowly."); the 0.6B model has none and speaks at its own pace.
// The helpers start with the first call of ready() (main.ts calls it at start when a device speaks with Qwen; else the
// first sentence that asks for Qwen starts them and goes to the macOS voice while they load).
export class QwenEngine implements StreamEngine {
  readonly lanes: Lanes<QwenHelper>;
  private instructs: boolean;
  private started: Promise<void> | null = null;
  private onLoaded: (ev: object) => void;
  constructor(helpers: QwenHelper[], instructs = false, onLoaded: (ev: object) => void = () => {}) {
    this.lanes = new Lanes(helpers, false); this.instructs = instructs; this.onLoaded = onLoaded;
  }
  get helpers() { return this.lanes.workers; }
  // Starts every helper; resolves when all are ready.
  start(): Promise<void> {
    const t0 = Date.now();
    this.started ??= Promise.all(this.lanes.workers.map(h => h.start())).then(
      () => this.onLoaded({ ready: true, load_ms: Date.now() - t0 }),
      e => { this.onLoaded({ ready: false, why: (e as Error).message.slice(0, 120) }); });
    return this.started;
  }
  ready() { if (!this.started) void this.start(); return this.lanes.workers.some(h => h.ready); }
  async stream(r: SpeakReq, onChunk: OnChunk, onStart: () => void): Promise<void> {
    const lease = await this.lanes.acquire(r.key, r.signal);
    try {
      const h = lease.worker.ready ? lease.worker : this.lanes.workers.find(x => x.ready);
      if (!h) throw new Error("qwen helper not ready");
      await h.stream({ text: r.text, lang: r.lang, speaker: r.speaker, instruct: this.instructs ? rateInstruct(r.rate) : "" }, onChunk, onStart, r.signal);
    } finally { lease.release(); }
  }
  close() { for (const h of this.lanes.workers) h.close(); }
}

// The speaking rate (words per minute, 0 = normal) as a style instruction for the 1.7B model.
export function rateInstruct(rate: number): string {
  if (!rate || Math.abs(rate - RATE_NORMAL) < 20) return "";
  return rate < RATE_NORMAL ? (rate < 140 ? "Speak very slowly." : "Speak slowly.") : (rate > 240 ? "Speak very fast." : "Speak quickly.");
}
