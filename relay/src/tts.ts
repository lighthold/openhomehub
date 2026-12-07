// Speech out, PCM16 LE mono at 24 kHz (the device's playback rate), sentence by sentence. Engines (tts.engine, and per
// device by voice):
//
// - qwen (the default): Qwen3-TTS on the GPU in a persistent local helper (qwen.ts, qwend/qwend.py). It streams: the
//   first piece of a sentence is there after about 0.15 s, while the rest is still being made.
// - elevenlabs, fishaudio (opt-in, with your own API key): the vendor's streaming HTTP API (cloudtts.ts).
// - macos: the Mac's own voices, through two renderers:
//   - speechd: a small Swift helper (speechd/speechd.swift) that stays running with AVSpeechSynthesizer and the voices
//     loaded. A sentence comes back in 30 to 300 ms. The relay builds it with swiftc (Xcode Command Line Tools) into
//     <data dir>/bin the first time, in the background, and uses `say` until it is ready.
//   - say: `say` renders each sentence to a temporary WAV, which is read back and deleted. Each call starts a process
//     and loads the voice, about a second before the audio exists.
//
// Every sentence falls back down the chain cloud engine -> qwen -> macos when its engine is missing, fails, or sends
// no audio within tts.firstChunkMs, so a device is never left silent; a sentence that already played in part is not
// repeated. Voices per language, the speaking rate and the engine come from the personal settings (config.json tts.*,
// changed by voice and kept in state.json); `say -v '?'` lists the installed macOS voices. Nothing is kept: no audio is
// written to disk except say's temporary file while it is read.
import { spawn, spawnSync, type ChildProcess } from "node:child_process";
import { createHash } from "node:crypto";
import { existsSync, mkdirSync, mkdtempSync, readFileSync, renameSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { wavPcm } from "./logic.ts";
import { redact } from "./cloudtts.ts";
import { Lanes } from "./pool.ts";

export const OUT_RATE = 24000;
export type Lang = "de" | "en";
export type Engine = "qwen" | "macos" | "elevenlabs" | "fishaudio";
export const ENGINES: readonly Engine[] = ["qwen", "macos", "elevenlabs", "fishaudio"];
export type OtherEngine = Exclude<Engine, "macos">;
// One device's voice: the engine, the macOS voice and the Qwen speaker per language, and the speaking rate. Without an
// engine (older callers and tests) it is macOS.
export type VoiceSettings = () => { voices: { de: string; en: string }; rate: number; engine?: Engine; speakers?: { de: string; en: string } };
export type OnChunk = (pcm: Uint8Array) => void;
// One sentence for one device: its engine, voices and rate (each device has its own personal settings).
export type SpeakReq = { key: string; text: string; lang: Lang; engine: Engine; voice: string; speaker: string; rate: number; signal?: AbortSignal };
type Req = SpeakReq;
const req = (key: string, text: string, lang: Lang, s: ReturnType<VoiceSettings>, signal?: AbortSignal): Req =>
  ({ key, text, lang, engine: s.engine ?? "macos", voice: s.voices[lang], speaker: s.speakers?.[lang] ?? "", rate: s.rate, signal });

export interface Synthesizer {
  // PCM16 LE mono at OUT_RATE for one piece of text in the given language. With onChunk the audio also arrives in pieces
  // while it is being made (every byte once, in order); the promise still resolves with all of it.
  synth(text: string, lang: Lang, signal?: AbortSignal, onChunk?: OnChunk): Promise<Uint8Array>;
  close?(): void;
}

// A streaming engine other than the macOS voices. onStart: the engine starts on this sentence now (after waiting for its
// helper), which starts the first-chunk clock. Rejects with signal.reason when aborted.
export interface StreamEngine {
  ready(): boolean;
  stream(r: SpeakReq, onChunk: OnChunk, onStart: () => void): Promise<void>;
  close(): void;
}

export class SayTts implements Synthesizer {
  private dir = mkdtempSync(join(tmpdir(), "openhomehub-tts-"));
  private n = 0;
  private settings: VoiceSettings;
  private queues = new Map<string, Promise<unknown>>();
  constructor(settings: VoiceSettings) { this.settings = settings; }

  // One `say` at a time per device: several at once slow each other down, and the first sentence is the one that is
  // waited for. Devices do not wait for each other.
  synth(text: string, lang: Lang, signal?: AbortSignal): Promise<Uint8Array> {
    return this.run(req("", text, lang, this.settings(), signal));
  }
  run(r: Req): Promise<Uint8Array> {
    const run = (this.queues.get(r.key) ?? Promise.resolve()).then(() => this.render(r));
    const tail = run.catch(() => {});
    this.queues.set(r.key, tail);
    tail.then(() => { if (this.queues.get(r.key) === tail) this.queues.delete(r.key); });
    return run;
  }
  private render({ text, voice, rate, signal }: Req): Promise<Uint8Array> {
    if (signal?.aborted) return Promise.reject(signal.reason ?? new Error("aborted"));
    const file = join(this.dir, `${process.pid}-${++this.n}.wav`);
    const args = ["-v", voice, "-o", file, "--file-format=WAVE", `--data-format=LEI16@${OUT_RATE}`, "-f", "-"];
    if (rate > 0) args.push("-r", String(rate));
    return new Promise((resolve, reject) => {
      const p = spawn("say", args, { stdio: ["pipe", "ignore", "pipe"], signal });
      let err = "";
      p.stderr.on("data", d => { err += d; });
      p.on("error", e => { rmSync(file, { force: true }); reject(e); });
      p.on("close", code => {
        try {
          if (code !== 0) throw new Error(`say exited ${code}: ${err.trim().slice(0, 200)}`);
          const { rate, pcm } = wavPcm(readFileSync(file));
          if (rate !== OUT_RATE) throw new Error(`say wrote ${rate} Hz`);
          resolve(new Uint8Array(pcm));
        } catch (e) { reject(e); } finally { rmSync(file, { force: true }); }
      });
      p.stdin.end(text);
    });
  }

  close() { rmSync(this.dir, { recursive: true, force: true }); }
}

// ---- speechd: the persistent helper ----
type Job = { parts: Uint8Array[]; onChunk?: OnChunk; resolve(pcm: Uint8Array): void; reject(e: Error): void };

// Talks the helper's frame protocol (speechd.swift): one JSON job per line in, framed PCM out. Jobs run in order.
export class SpeechdTts implements Synthesizer {
  private child: ChildProcess | null = null;
  private jobs = new Map<number, Job>();
  private nextId = 1;
  private buf: Buffer = Buffer.alloc(0);
  private exits: number[] = [];
  private command: string[];
  private settings: VoiceSettings;
  private log: (ev: object) => void;
  failed = false;                           // crashed three times within a minute: given up
  constructor(command: string[], settings: VoiceSettings, log: (ev: object) => void = () => {}) {
    this.command = command; this.settings = settings; this.log = log;
  }

  private start(): ChildProcess {
    if (this.child && this.child.exitCode === null && !this.child.killed) return this.child;
    const [cmd, ...args] = this.command;
    const child = spawn(cmd, args, { stdio: ["pipe", "pipe", "ignore"] });
    this.buf = Buffer.alloc(0);
    child.stdout!.on("data", (d: Buffer) => this.onData(d));
    child.stdin!.on("error", () => {});
    const gone = (why: string) => {
      if (this.child !== child) return;
      this.child = null;
      for (const j of this.jobs.values()) j.reject(new Error(`speechd ${why}`));
      this.jobs.clear();
      const now = Date.now();
      this.exits = [...this.exits.filter(t => now - t < 60_000), now];
      if (this.exits.length >= 3) this.failed = true;
      this.log({ ev: "speechd_exit", why, failed: this.failed });
    };
    child.on("error", e => gone("error: " + e.message.slice(0, 80)));
    child.on("exit", code => gone(`exited ${code}`));
    this.child = child;
    return child;
  }

  private onData(d: Buffer) {
    this.buf = this.buf.length ? Buffer.concat([this.buf, d]) : d;
    while (this.buf.length >= 8) {
      const id = this.buf.readUInt32LE(0), n = this.buf.readInt32LE(4);
      if (n > 0 && this.buf.length < 8 + n) return;
      const job = this.jobs.get(id);
      if (n > 0 && job) { const c = new Uint8Array(this.buf.subarray(8, 8 + n)); job.parts.push(c); job.onChunk?.(c); }
      else if (job) {
        this.jobs.delete(id);
        if (n < 0) job.reject(new Error("speechd: unknown voice"));
        else job.resolve(concat(job.parts));
      }
      this.buf = this.buf.subarray(8 + Math.max(0, n));
    }
  }

  synth(text: string, lang: Lang, signal?: AbortSignal, onChunk?: OnChunk): Promise<Uint8Array> {
    return this.run(req("", text, lang, this.settings(), signal), onChunk);
  }
  run({ text, voice, rate, signal }: Pick<Req, "text" | "voice" | "rate" | "signal">, onChunk?: OnChunk): Promise<Uint8Array> {
    if (signal?.aborted) return Promise.reject(signal.reason ?? new Error("aborted"));
    const child = this.start();
    const id = this.nextId; this.nextId = this.nextId % 0x7fffffff + 1;
    return new Promise<Uint8Array>((resolve, reject) => {
      // An aborted job is dropped here; the helper still finishes it and its frames are ignored.
      const onAbort = () => { this.jobs.delete(id); reject(signal!.reason ?? new Error("aborted")); };
      signal?.addEventListener("abort", onAbort, { once: true });
      const off = () => signal?.removeEventListener("abort", onAbort);
      this.jobs.set(id, { parts: [], onChunk, resolve: p => { off(); resolve(p); }, reject: e => { off(); reject(e); } });
      child.stdin!.write(JSON.stringify({ id, text, voice, rate }) + "\n");
    });
  }

  pid(): number | undefined { return this.child?.pid; }
  close() { const c = this.child; this.child = null; c?.stdin?.end(); c?.kill(); }
}

export function concat(parts: Uint8Array[]): Uint8Array {
  const out = new Uint8Array(parts.reduce((n, p) => n + p.byteLength, 0));
  let o = 0; for (const p of parts) { out.set(p, o); o += p.byteLength; }
  return out;
}

// Builds speechd.swift into <binDir>/speechd-<hash> with swiftc (a few seconds, once per source version). Returns the
// binary, or null when swiftc is missing or the build fails.
export const SPEECHD_SOURCE = resolve(import.meta.dirname, "../speechd/speechd.swift");
export function speechdBinary(binDir: string, source = SPEECHD_SOURCE): string {
  const hash = createHash("sha256").update(readFileSync(source)).digest("hex").slice(0, 10);
  return join(binDir, `speechd-${hash}`);
}
export function buildSpeechd(binDir: string, source = SPEECHD_SOURCE): Promise<string | null> {
  const bin = speechdBinary(binDir, source);
  if (existsSync(bin)) return Promise.resolve(bin);
  mkdirSync(binDir, { recursive: true });
  return new Promise(res => {
    const p = spawn("swiftc", ["-O", "-o", bin + ".tmp", source], { stdio: "ignore" });
    p.on("error", () => res(null));
    p.on("exit", code => {
      if (code !== 0) { rmSync(bin + ".tmp", { force: true }); res(null); return; }
      renameSync(bin + ".tmp", bin); res(bin);
    });
  });
}

// The voice of the relay: per sentence the device's engine, falling back to the next one in the chain (cloud -> qwen ->
// macos). The macOS voices use speechd once it is built and running, `say` before that and if speechd fails. A speech
// helper renders one sentence at a time, so several devices get a pool of helpers (tts.pool, pool.ts): a device's
// sentences stay on one helper and another device's go to another one. forDevice(id, settings) gives one device's view,
// with its own engine, voices and rate.
export type TtsOptions = {
  firstChunkMs: number;            // no audio this long after an engine started a sentence: the next engine speaks it
  stallMs: number;                 // no more audio this long in the middle of a sentence: the sentence ends there
  cooldownMs: number;              // a cloud engine that failed is skipped this long (straight to the next one)
};
export const TTS_DEFAULTS: TtsOptions = { firstChunkMs: 1500, stallMs: 5000, cooldownMs: 60_000 };
const NEXT: Record<Engine, Engine[]> = { elevenlabs: ["elevenlabs", "qwen", "macos"], fishaudio: ["fishaudio", "qwen", "macos"], qwen: ["qwen", "macos"], macos: ["macos"] };

export class AutoTts implements Synthesizer {
  private say: SayTts | Synthesizer;
  private fast: Lanes<SpeechdTts> | null = null;
  private engines = new Map<OtherEngine, StreamEngine>();
  private skipUntil = new Map<OtherEngine, number>();
  private quiet = new Map<string, number>();
  private log: (ev: object) => void;
  private settings: VoiceSettings;
  private opts: TtsOptions;
  // Hides secrets (API keys) in error messages before they are logged; setupVoices (main.ts) adds the keys themselves.
  redact: (s: string) => string = s => redact(s);
  constructor(settings: VoiceSettings, log: (ev: object) => void, say: Synthesizer = new SayTts(settings), opts: Partial<TtsOptions> = {}) {
    this.settings = settings; this.log = log; this.say = say; this.opts = { ...TTS_DEFAULTS, ...opts };
  }
  // Starts the helpers (building them first if needed) and loads both voices in each, so the first answer is fast too.
  async useSpeechd(command: string[] | null, size = 1): Promise<boolean> {
    if (!command) { this.log({ ev: "tts_engine", engine: "say", why: "speechd unavailable" }); return false; }
    const all = Array.from({ length: Math.max(1, size) }, (_, i) => new SpeechdTts(command, this.settings, e => this.log({ ...e, helper: i })));
    try {
      const t0 = Date.now(), { voices } = this.settings();
      await Promise.all(all.flatMap(s => (["de", "en"] as const).map(l => s.run({ text: ".", voice: voices[l], rate: 0, signal: AbortSignal.timeout(20_000) }))));
      this.fast = new Lanes(all, false);
      this.log({ ev: "tts_engine", engine: "speechd", helpers: all.length, warm_ms: Date.now() - t0 });
      return true;
    } catch (e) {
      for (const s of all) s.close();
      this.log({ ev: "tts_engine", engine: "say", why: (e as Error).message.slice(0, 80) });
      return false;
    }
  }
  // Adds (or replaces) an engine other than macOS; until it is ready its sentences go down the chain.
  useEngine(name: OtherEngine, engine: StreamEngine) { this.engines.get(name)?.close(); this.engines.set(name, engine); }
  // The engines a device can switch to: macOS always, the others once they are set up (Qwen installed, a key found).
  available(): Engine[] { return ["macos", ...ENGINES.filter(e => e !== "macos" && this.engines.has(e as OtherEngine))]; }
  // Which macOS renderer runs.
  macos(): "speechd" | "say" { return this.fast && this.fast.workers.some(s => !s.failed) ? "speechd" : "say"; }
  helpers(): SpeechdTts[] { return this.fast?.workers ?? []; }
  synth(text: string, lang: Lang, signal?: AbortSignal, onChunk?: OnChunk): Promise<Uint8Array> {
    return this.run(req("", text, lang, this.settings(), signal), onChunk);
  }
  forDevice(key: string, settings: VoiceSettings): Synthesizer {
    return { synth: (text, lang, signal, onChunk) => this.run(req(key, text, lang, settings(), signal), onChunk) };
  }

  private async run(r: Req, onChunk?: OnChunk): Promise<Uint8Array> {
    const parts: Uint8Array[] = [];
    const emit: OnChunk = c => { parts.push(c); onChunk?.(c); };
    const chain = NEXT[r.engine] ?? NEXT.macos;
    for (let i = 0; i < chain.length; i++) {
      const name = chain[i], next = chain[i + 1];
      if (name === "macos") { await this.macosSpeak(r, emit); break; }
      const eng = this.engines.get(name);
      const skip = !eng ? "not set up" : !eng.ready() ? "not ready" : (this.skipUntil.get(name) ?? 0) > Date.now() ? "cooling down" : "";
      if (skip) { this.once(`${name}:${skip}`, { ev: "tts_fallback", from: name, to: next, why: skip }); continue; }
      let got = 0;
      try {
        await this.attempt(eng!, r, c => { got += c.byteLength; emit(c); });
        this.skipUntil.delete(name);
        break;
      } catch (e) {
        if (r.signal?.aborted) throw e;
        const why = this.redact((e as Error).message ?? String(e)).slice(0, 120), timeout = (e as Error).name === "TimeoutError";
        if (got) { this.log({ ev: "tts_cut", engine: name, why, timeout }); break; }
        this.log({ ev: "tts_fallback", from: name, to: next, why, timeout });
        if (name !== "qwen") this.skipUntil.set(name, Date.now() + this.opts.cooldownMs);
      }
    }
    return concat(parts);
  }
  // At most one such line a minute (an engine that is not set up would otherwise log every sentence).
  private once(key: string, ev: object) {
    const now = Date.now();
    if ((this.quiet.get(key) ?? 0) > now) return;
    this.quiet.set(key, now + 60_000); this.log(ev);
  }
  // One engine for one sentence, with the first-chunk and stall timeouts. Chunks after an abort are dropped.
  private attempt(eng: StreamEngine, r: Req, emit: OnChunk): Promise<void> {
    const ac = new AbortController(), signal = r.signal ? AbortSignal.any([r.signal, ac.signal]) : ac.signal;
    let timer: ReturnType<typeof setTimeout> | undefined, first = true;
    const arm = (ms: number) => {
      clearTimeout(timer);
      timer = setTimeout(() => ac.abort(new DOMException(first ? `no audio within ${ms} ms` : `audio stalled for ${ms} ms`, "TimeoutError")), ms);
    };
    return new Promise<void>((resolve, reject) => {
      if (signal.aborted) { reject(signal.reason); return; }
      signal.addEventListener("abort", () => reject(signal.reason), { once: true });
      eng.stream({ ...r, signal }, c => { if (signal.aborted) return; first = false; arm(this.opts.stallMs); emit(c); }, () => { if (first) arm(this.opts.firstChunkMs); })
        .then(resolve, reject);
    }).finally(() => clearTimeout(timer));
  }
  private async macosSpeak(r: Req, emit: OnChunk) {
    let got = 0;
    const out: OnChunk = c => { got += c.byteLength; emit(c); };
    if (this.fast && this.fast.workers.some(s => !s.failed)) {
      const lease = await this.fast.acquire(r.key, r.signal);
      try {
        if (!lease.worker.failed) { await lease.worker.run(r, out); return; }
      } catch (e) {
        if (r.signal?.aborted) throw e;
        this.log({ ev: "speechd_failed", helper: lease.index, err: (e as Error).message.slice(0, 80) });
        if (got) return;                                    // part of it played: not again
      } finally { lease.release(); }
    }
    out(this.say instanceof SayTts ? await this.say.run(r) : await this.say.synth(r.text, r.lang, r.signal));
  }
  close() {
    for (const s of this.fast?.workers ?? []) s.close();
    for (const e of this.engines.values()) e.close();
    this.say.close?.();
  }
}
// The voices `say` knows, by name and locale ("Anna", "de_DE"). Names may contain spaces and parentheses.
export function parseVoiceList(out: string): { name: string; locale: string }[] {
  return out.split("\n").map(l => /^(.+?)\s+([a-z]{2,3}_[A-Z0-9]{2,3})\s+#/.exec(l)).filter(m => m !== null)
    .map(m => ({ name: m![1].trim(), locale: m![2] }));
}
export function installedVoices(): { name: string; locale: string }[] {
  const r = spawnSync("say", ["-v", "?"], { encoding: "utf8", timeout: 5000 });
  return r.status === 0 ? parseVoiceList(r.stdout) : [];
}
