// The end-of-turn models: Silero VAD and Smart Turn v3.2, each loaded once for the whole relay and shared by every
// device (each device's detector keeps its own state, smartturn.ts).
//
// The model files are not in the repository: install.sh downloads them into <data dir>/models from pinned URLs (a
// release tag and a commit) and checks their SHA-256; the relay checks the SHA-256 again when it loads them, and uses
// the energy detector (vad.ts) when a file is missing or does not match. Licences: NOTICE and the README.
import { createHash } from "node:crypto";
import { createReadStream, existsSync, mkdirSync, renameSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { Worker } from "node:worker_threads";
import { SmartEndpointer } from "./smartturn.ts";
import { Endpointer, type Detector, type OnVadEvent, type VadConfig } from "./vad.ts";

export type ModelSpec = { file: string; url: string; sha256: string; bytes: number; licence: string; source: string };
export const MODELS: Record<"vad" | "turn", ModelSpec> = {
  vad: {
    file: "silero_vad.onnx", bytes: 2_327_524, licence: "MIT", source: "https://github.com/snakers4/silero-vad (v6.2.3)",
    url: "https://raw.githubusercontent.com/snakers4/silero-vad/v6.2.3/src/silero_vad/data/silero_vad.onnx",
    sha256: "1a153a22f4509e292a94e67d6f9b85e8deb25b4988682b7e174c65279d8788e3",
  },
  turn: {
    file: "smart-turn-v3.2-cpu.onnx", bytes: 8_679_182, licence: "BSD-2-Clause", source: "https://huggingface.co/pipecat-ai/smart-turn-v3 (v3.2, int8)",
    url: "https://huggingface.co/pipecat-ai/smart-turn-v3/resolve/f766f81d3cfdf7737ac64aad813d91bbfd56bf93/smart-turn-v3.2-cpu.onnx",
    sha256: "2bb026316b14a660486a75b1733cd3fbab8c2fd0314dc9af7be49f8cca967e4f",
  },
};

export async function sha256File(path: string): Promise<string> {
  const h = createHash("sha256");
  for await (const chunk of createReadStream(path)) h.update(chunk as Buffer);
  return h.digest("hex");
}

// Downloads every model that is missing or does not match its SHA-256 into `dir`. Returns what it did per file.
export async function downloadModels(dir: string, fetchFn: typeof fetch = fetch, specs: Record<string, ModelSpec> = MODELS): Promise<string[]> {
  mkdirSync(dir, { recursive: true, mode: 0o700 });
  const out: string[] = [];
  for (const m of Object.values(specs)) {
    const path = join(dir, m.file);
    if (existsSync(path) && await sha256File(path) === m.sha256) { out.push(`${m.file}: present`); continue; }
    const res = await fetchFn(m.url, { redirect: "follow", signal: AbortSignal.timeout(120_000) });
    if (!res.ok) throw new Error(`${m.file}: HTTP ${res.status}`);
    const body = Buffer.from(await res.arrayBuffer());
    const got = createHash("sha256").update(body).digest("hex");
    if (got !== m.sha256) throw new Error(`${m.file}: SHA-256 ${got} does not match the pinned ${m.sha256}`);
    const tmp = path + ".part";
    writeFileSync(tmp, body, { mode: 0o600 });
    renameSync(tmp, path);
    out.push(`${m.file}: downloaded (${body.length} bytes)`);
  }
  return out;
}

// The interface the model-based detector needs; tests pass fakes.
export interface TurnModel {
  // Silero: 576 samples (64 of context and a 512-sample chunk) and the stream's 2x1x128 state.
  vad(input: Float32Array, state: Float32Array): Promise<{ prob: number; state: Float32Array }>;
  // Smart Turn: the probability that the turn is complete, from the turn's audio so far.
  turn(audio: Float32Array): Promise<number>;
}

type Pending = { resolve(v: Record<string, unknown>): void; reject(e: Error): void; timer: ReturnType<typeof setTimeout> };
class ModelWorker {
  private w: Worker;
  private seq = 0;
  private pending = new Map<number, Pending>();
  dead: string | null = null;
  ready: Promise<void>;
  constructor(role: "vad" | "turn", path: string, threads: number) {
    this.w = new Worker(new URL("./turn-worker.ts", import.meta.url), { workerData: { role, path, threads }, execArgv: [] });
    this.w.unref();
    this.ready = new Promise((res, rej) => {
      this.w.on("message", (m: { id?: number; ready?: boolean; error?: string } & Record<string, unknown>) => {
        if (m.ready) { res(); return; }
        const p = this.pending.get(m.id!);
        if (!p) return;
        this.pending.delete(m.id!); clearTimeout(p.timer);
        if (m.error) p.reject(new Error(m.error)); else p.resolve(m);
      });
      const fail = (why: string) => {
        this.dead ??= why;
        rej(new Error(why));
        for (const p of this.pending.values()) { clearTimeout(p.timer); p.reject(new Error(why)); }
        this.pending.clear();
      };
      this.w.on("error", (e: unknown) => fail(e instanceof Error ? e.message : String(e)));
      this.w.on("exit", code => fail(`worker exited (${code})`));
    });
    this.ready.catch(() => {});
  }
  call(msg: Record<string, unknown>, timeoutMs: number, transfer: ArrayBuffer[] = []): Promise<Record<string, unknown>> {
    if (this.dead) return Promise.reject(new Error(this.dead));
    const id = ++this.seq;
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => { this.pending.delete(id); reject(new Error("model timeout")); }, timeoutMs);
      this.pending.set(id, { resolve, reject, timer });
      this.w.postMessage({ id, ...msg }, transfer);
    });
  }
  async close() { this.dead ??= "closed"; await this.w.terminate(); }
}

// Both models in their own worker threads: a Smart Turn run (about 20 ms) never holds up another device's Silero chunk.
export class WorkerModels implements TurnModel {
  private v: ModelWorker;
  private t: ModelWorker;
  private constructor(v: ModelWorker, t: ModelWorker) { this.v = v; this.t = t; }
  get dead(): string | null { return this.v.dead ?? this.t.dead; }

  // Checks both files' SHA-256, then starts the workers. Throws when a file is missing, wrong, or does not load.
  static async start(dir: string): Promise<WorkerModels> {
    for (const m of Object.values(MODELS)) {
      const path = join(dir, m.file);
      if (!existsSync(path)) throw new Error(`${m.file} is missing (run scripts/install.sh)`);
      if (await sha256File(path) !== m.sha256) throw new Error(`${m.file} does not match its SHA-256 (run scripts/install.sh)`);
    }
    const models = new WorkerModels(new ModelWorker("vad", join(dir, MODELS.vad.file), 1), new ModelWorker("turn", join(dir, MODELS.turn.file), 4));
    try { await Promise.all([models.v.ready, models.t.ready]); }
    catch (e) { await models.close(); throw e; }
    return models;
  }
  async vad(input: Float32Array, state: Float32Array) {
    const r = await this.v.call({ input, state }, 1000);
    return { prob: r.prob as number, state: r.state as Float32Array };
  }
  async turn(audio: Float32Array) {
    const copy = audio.slice();                                     // transferred, so the caller keeps its buffer
    return (await this.t.call({ audio: copy }, 2000, [copy.buffer])).prob as number;
  }
  async close() { await Promise.all([this.v.close(), this.t.close()]); }
}

type Log = (ev: object) => void;
const RETRY_MS = 60_000;

// What the relay holds: makes a detector per turn, model-based while the models work, energy otherwise.
export class TurnDetection {
  private models: (TurnModel & { dead?: string | null; close?(): Promise<void> }) | null = null;
  private loading: Promise<void> | null = null;
  private lastTry = 0;
  private loaded = false;                                           // retry after a worker died, not after a missing file
  private cfg: VadConfig;
  private dir: string;
  private log: Log;
  private load: (dir: string) => Promise<TurnModel & { dead?: string | null; close?(): Promise<void> }>;
  constructor(cfg: VadConfig, dir: string, log: Log, load: (dir: string) => Promise<TurnModel & { dead?: string | null; close?(): Promise<void> }> = WorkerModels.start) {
    this.cfg = cfg; this.dir = dir; this.log = log; this.load = load;
  }
  get engine(): "smart" | "energy" { return this.models && !this.models.dead ? "smart" : "energy"; }

  start(): Promise<void> {
    if (this.cfg.engine === "energy") { this.log({ ev: "vad_engine", engine: "energy", why: "config" }); return Promise.resolve(); }
    if (this.loading) return this.loading;
    this.lastTry = Date.now();
    const t0 = Date.now();
    this.loading = this.load(this.dir).then(m => {
      this.models = m; this.loaded = true;
      this.log({ ev: "vad_engine", engine: "smart", load_ms: Date.now() - t0 });
    }, e => {
      this.log({ ev: "vad_engine", engine: "energy", why: (e as Error).message.slice(0, 160) });
    }).finally(() => { this.loading = null; });
    return this.loading;
  }

  create(onEvent: OnVadEvent): Detector {
    const m = this.models;
    if (m?.dead) {                                                  // a worker died: energy until the models load again
      this.log({ ev: "vad_engine", engine: "energy", why: m.dead.slice(0, 160) });
      this.models = null; void m.close?.();
    }
    if (this.models) return new SmartEndpointer(this.cfg, this.models, onEvent);
    if (this.loaded && !this.loading && Date.now() - this.lastTry > RETRY_MS) void this.start();
    return new Endpointer(this.cfg, onEvent);
  }
  async close() { await this.loading; await this.models?.close?.(); this.models = null; }
}
