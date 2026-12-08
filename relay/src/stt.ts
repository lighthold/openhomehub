// Speech to text with Hex (https://github.com/anomalyco/hex, MIT) through its TypeScript SDK @kitlangton/hex. One
// helper process ("hex service --embedded") stays up with the model loaded; the Hex app itself need not run.
//
// Model: cohere_transcribe_2 (Cohere Transcribe 2, Apache-2.0) with language "auto" by default: 14 languages, German
// and English included, with language detection, and a short question in about 100 to 200 ms on Apple Silicon. The
// SDK 0.3.1 cannot list Hex 3.7's catalog and its ModelId type predates this model (it rejects ids it does not know
// when listing), but loading and transcribing any id Hex knows works; `hex model list --json` shows the catalog.
import * as Hex from "@kitlangton/hex";
import { Lanes } from "./pool.ts";

export interface Transcriber {
  transcribe(wav: Uint8Array, signal?: AbortSignal): Promise<string>;
  close(): Promise<void>;
}

export interface Helper extends Transcriber { start(): Promise<unknown>; running(): boolean }

export class HexTranscriber implements Transcriber, Helper {
  private tr: Hex.Transcriber | null = null;
  private starting: Promise<Hex.Transcriber> | null = null;
  private opts: { command: string[]; model: string; language: string };
  constructor(opts: { command: string[]; model: string; language: string }) { this.opts = opts; }

  // Starts the helper and loads the model (downloads it first if Hex does not have it yet).
  start(): Promise<Hex.Transcriber> {
    if (this.tr) return Promise.resolve(this.tr);
    this.starting ??= Hex.create({ command: this.opts.command as [string, ...string[]], model: this.opts.model as Hex.ModelId, language: this.opts.language })
      .then(t => { this.tr = t; return t; })
      .finally(() => { this.starting = null; });
    return this.starting;
  }

  async transcribe(wav: Uint8Array, signal?: AbortSignal): Promise<string> {
    const tr = await this.start();
    try {
      return (await tr.transcribe(wav, { signal })).transcript.trim();
    } catch (e) {
      // A cancelled transcription closes the helper (the SDK cannot interrupt native inference otherwise), and a
      // crashed helper is gone too: start a fresh one next time.
      if (this.tr === tr) { this.tr = null; tr.close().catch(() => {}); }
      throw e;
    }
  }

  running() { return this.tr !== null; }
  pid(): number | undefined { return this.tr?.pid; }
  async close() { const t = this.tr; this.tr = null; await t?.close(); }
}

// Several Hex helpers for several devices: a Hex helper takes one transcription at a time (a second one at the same
// time is refused with 429 "queue-full"), so each request gets a helper of its own and waits only when every helper is
// busy (pool.ts). A helper that was closed by a cancelled request is started again in the background, so it is warm
// for the next one. forDevice(id) gives one device's view; all views share the helpers.
export class SttPool {
  readonly lanes: Lanes<Helper>;
  private closed = false;
  private log: (ev: object) => void;
  constructor(helpers: Helper[], log: (ev: object) => void = () => {}) { this.lanes = new Lanes(helpers, true); this.log = log; }
  static hex(opts: { command: string[]; model: string; language: string }, size: number, log?: (ev: object) => void): SttPool {
    return new SttPool(Array.from({ length: size }, () => new HexTranscriber(opts)), log);
  }
  get size() { return this.lanes.size; }
  // Loads the model in every helper (in parallel), so no first question waits for it.
  start(): Promise<unknown> { return Promise.all(this.lanes.workers.map(h => h.start())); }
  forDevice(key: string): Transcriber {
    return { transcribe: (wav, signal) => this.transcribe(key, wav, signal), close: async () => {} };
  }
  async transcribe(key: string, wav: Uint8Array, signal?: AbortSignal): Promise<string> {
    const lease = await this.lanes.acquire(key, signal);
    try { return await lease.worker.transcribe(wav, signal); }
    finally {
      lease.release();
      if (!this.closed && !lease.worker.running())          // closed by a cancel or a crash: warm it up again
        lease.worker.start().catch(e => this.log({ ev: "stt_restart_failed", helper: lease.index, err: (e as Error).message.slice(0, 80) }));
    }
  }
  async close() { this.closed = true; await Promise.all(this.lanes.workers.map(h => h.close().catch(() => {}))); }
}
