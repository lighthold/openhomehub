// Wake-word models: training (tools/wakeword/train.sh, run on this Mac), the shipped default model, and signing.
//
// Models are signed like firmware images (otasign.ts, ed25519), but with a key of their own that the relay holds,
// because the relay trains and signs models while it runs: ~/.config/openhomehub/wake-signing.key (OPENHOMEHUB_WAKE_KEY
// elsewhere), made on first use. firmware/build.sh puts its public half into the firmware as WAKE_PUBKEY. A model is
// data the device's interpreter runs, not code, and the firmware key never leaves the owner's hands, so a relay
// cannot use this key to change the firmware. What is signed names the model and how the device must use it:
//   openhomehub-wake-v1\nid=<id>\nbot=<agent>\nsize=<bytes>\nsha256=<hex>\ncutoff=<0..255>\nwindow=<n>\narena=<bytes>\n
import { spawn } from "node:child_process";
import { createHash, sign, type KeyObject } from "node:crypto";
import { crc32 } from "node:zlib";
import { copyFileSync, mkdirSync, readFileSync, rmSync } from "node:fs";
import { homedir } from "node:os";
import { join, resolve } from "node:path";
import type { Lang, TrainJob, Trainer, WakeModel } from "./bots.ts";
import { configDir, envVar } from "./names.ts";

export const WAKE_KEY_FILE = (env = process.env, home = homedir()) => envVar("WAKE_KEY", env) || join(configDir(home), "wake-signing.key");
export const TRAIN_SCRIPT = resolve(import.meta.dirname, "..", "..", "tools", "wakeword", "train.sh");
export const MODELS_DIR = resolve(import.meta.dirname, "..", "models");    // okay_nabu (Apache-2.0, see models/NOTICE)
export const WAKE_MAX = 96 * 1024;                                          // a flash slot (firmware wake_store.cpp kSlotSize)

export function fitsWakeStore(agent: string): boolean {
  return !!agent && !agent.includes("\0") && Buffer.byteLength(agent) <= 48;
}

export type ModelFields = { id: string; bot: string; size: number; sha256: string; cutoff: number; window: number; arena: number };
export function wakeManifest(m: ModelFields): string {
  return `openhomehub-wake-v1\nid=${m.id}\nbot=${m.bot}\nsize=${m.size}\nsha256=${m.sha256}\ncutoff=${m.cutoff}\nwindow=${m.window}\narena=${m.arena}\n`;
}

type Manifest = { wake_word?: string; trained_languages?: string[]; micro?: { probability_cutoff?: number; sliding_window_size?: number; feature_step_size?: number; tensor_arena_size?: number };
                  quality?: { recall?: number; fa_per_hour?: number; near_miss_accepts?: number } };

// Reads a microWakeWord model (.tflite and its .json), copies it to `dir` as <id>.tflite and signs it for `bot`.
export function importModel(tflite: string, json: string, bot: string, dir: string, key: KeyObject): Omit<WakeModel, "wake" | "lang" | "at"> & { wake: string; lang: Lang } {
  const bytes = readFileSync(tflite), meta = JSON.parse(readFileSync(json, "utf8")) as Manifest;
  if (bytes.length < 1000 || bytes.length > WAKE_MAX) throw new Error(`model size ${bytes.length} is outside 1 KB..${WAKE_MAX / 1024} KB`);
  if (bytes.subarray(4, 8).toString("latin1") !== "TFL3") throw new Error("not a TFLite model");
  const micro = meta.micro ?? {};
  if ((micro.feature_step_size ?? 10) !== 10) throw new Error("the firmware takes models with a 10 ms feature step only");
  const sha256 = createHash("sha256").update(bytes).digest("hex"), id = sha256.slice(0, 16);
  const fields: ModelFields = {
    id, bot, size: bytes.length, sha256,
    cutoff: Math.round(Math.min(1, Math.max(0, micro.probability_cutoff ?? 0.97)) * 255),
    window: Math.max(1, Math.min(20, Math.round(micro.sliding_window_size ?? 5))),
    arena: Math.max(0, Math.round(micro.tensor_arena_size ?? 0)),
  };
  mkdirSync(dir, { recursive: true });
  const file = join(dir, `${id}.tflite`);
  copyFileSync(tflite, file);
  const q = meta.quality;
  return {
    ...fields, file, sig: sign(null, Buffer.from(wakeManifest(fields)), key).toString("hex"),
    wake: meta.wake_word ?? "", lang: (meta.trained_languages?.[0] === "de" ? "de" : "en"),
    ...(q && typeof q.recall === "number" ? { quality: { recall: q.recall, faPerHour: q.fa_per_hour ?? NaN, nearMiss: q.near_miss_accepts ?? NaN } } : {}),
  };
}

// The default bot's model, shipped in relay/models.
export function defaultModel(dir: string, key: KeyObject, bot: string): WakeModel {
  const m = importModel(join(MODELS_DIR, "okay_nabu.tflite"), join(MODELS_DIR, "okay_nabu.json"), bot, dir, key);
  return { ...m, wake: "Okay Nabu", lang: "en", at: "" };
}

// personal: the folder of a bot's own recordings for train.py --personal (wakeclips.ts), or null.
export type TrainerConfig = { command: string[]; home: string; modelsDir: string; quick: boolean; log(ev: object): void; personal?(agent: string): string | null };

// Runs the training script for one name. Progress lines are JSON ({"step": ...}); the last {"error": ...} line is the
// reason when it fails. Nothing the script prints is logged but the step names.
export function scriptTrainer(c: TrainerConfig, key: () => KeyObject): Trainer {
  return (job: TrainJob, signal: AbortSignal, progress: (step: string) => void) => new Promise((res, rej) => {
    const out = join(c.home, "out", `${job.agent}-${Date.now()}`);
    const [cmd, ...pre] = c.command.length ? c.command : ["bash", TRAIN_SCRIPT];
    const own = c.personal?.(job.agent) ?? null;
    const args = [...pre, "--home", c.home, "--name", job.wake, "--lang", job.lang, "--out", out, ...(c.quick ? ["--quick"] : []), ...(own ? ["--personal", own] : [])];
    mkdirSync(c.home, { recursive: true });
    const t0 = Date.now();
    const child = spawn(cmd, args, { stdio: ["ignore", "pipe", "pipe"], detached: false });
    let error = "", tail = "", buf = "";
    child.stdout.on("data", (d: Buffer) => {
      buf += d.toString();
      let i: number;
      while ((i = buf.indexOf("\n")) >= 0) {
        const line = buf.slice(0, i); buf = buf.slice(i + 1);
        try {
          const m = JSON.parse(line) as { step?: string; error?: string };
          if (m.error) error = String(m.error);
          if (m.step) { progress(m.step); c.log({ ev: "wake_train_step", agent: job.agent, step: String(m.step).slice(0, 40), s: Math.round((Date.now() - t0) / 1000) }); }
        } catch { /* not a progress line */ }
      }
    });
    child.stderr.on("data", (d: Buffer) => { tail = (tail + d.toString()).slice(-400); });
    const onAbort = () => child.kill("SIGTERM");
    signal.addEventListener("abort", onAbort, { once: true });
    child.once("error", e => { signal.removeEventListener("abort", onAbort); rej(new Error(`cannot start the trainer: ${e.message}`)); });
    child.once("exit", code => {
      signal.removeEventListener("abort", onAbort);
      if (signal.aborted) { rmSync(out, { recursive: true, force: true }); return rej(signal.reason ?? new Error("cancelled")); }
      if (code !== 0) return rej(new Error(error || `the trainer stopped with code ${code}: ${tail.trim().split("\n").at(-1) ?? ""}`.slice(0, 300)));
      try {
        const m = importModel(join(out, "model.tflite"), join(out, "model.json"), job.agent, c.modelsDir, key());
        c.log({ ev: "wake_trained", agent: job.agent, s: Math.round((Date.now() - t0) / 1000), bytes: m.size, ...(m.quality ? { recall: m.quality.recall, fa_h: m.quality.faPerHour } : {}) });
        const { wake: _w, lang: _l, ...rest } = m;
        res(rest);
      } catch (e) { rej(e as Error); }
    });
  });
}

// The device's wake-word store (firmware/openhomehub/wake_store.cpp has the layout) with these models in slots 0, 1, ...:
// build.sh flashes it to the "model" partition, so a new device knows "Okay Nabu" before it ever met the relay.
export const STORE = { magic: 0x57574f44, sector: 0x1000, slotsAt: 0x2000, slotSize: WAKE_MAX, entries: 16, entry: 160 };
export function storeImage(models: (ModelFields & { bytes: Uint8Array })[], partitionSize: number): Uint8Array {
  const slots = Math.min(Math.floor((partitionSize - STORE.slotsAt) / STORE.slotSize), STORE.entries);
  if (models.length > slots) throw new Error(`${models.length} models, the partition holds ${slots}`);
  const img = Buffer.alloc(STORE.slotsAt + models.length * STORE.slotSize, 0xff);
  const dir = Buffer.alloc(24 + STORE.entries * STORE.entry);
  models.forEach((m, i) => {
    if (m.bytes.length > STORE.slotSize || !/^[0-9a-f]{16}$/.test(m.id) || !fitsWakeStore(m.bot)) throw new Error(`model ${m.id} does not fit the store`);
    const e = 24 + i * STORE.entry;
    dir.writeUInt8(1, e); dir.writeUInt8(m.cutoff, e + 1); dir.writeUInt8(m.window, e + 2);
    dir.writeUInt32LE(m.size, e + 4); dir.writeUInt32LE(m.arena, e + 8);
    dir.write(m.id, e + 12, "latin1"); dir.write(m.bot, e + 29, "utf8");
    Buffer.from(m.sha256, "hex").copy(dir, e + 120);
    Buffer.from(m.bytes).copy(img, STORE.slotsAt + i * STORE.slotSize);
  });
  dir.writeUInt32LE(STORE.magic, 0); dir.writeUInt32LE(1, 4); dir.writeUInt32LE(1, 8); dir.writeUInt32LE(STORE.slotSize, 12);
  dir.writeUInt32LE(STORE.entries, 16); dir.writeUInt32LE(crc32(dir.subarray(24)), 20);
  img.fill(0xff, 0, STORE.slotsAt);
  dir.copy(img, 0);
  return new Uint8Array(img);
}
