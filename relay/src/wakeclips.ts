// Personal wake-word samples: short recordings of real wakes and near misses from the household's own devices, which
// the next training of that bot's wake word adds to the synthetic voices (tools/wakeword/train.py --personal).
//
// Opt-in (bots.personalSamples, default off). Stored only here, in <data>/wakeword/personal/<bot>/{wake,near}/, as
// 16 kHz mono WAV files; nothing is uploaded anywhere, and the training runs on this Mac. Deleted: all of them when
// personalSamples is off at relay start (so turning it off withdraws the consent), a bot's when the bot is removed or
// its wake word changes (they are recordings of the old word), and by hand by deleting the folder.
//
// The device sends a clip with POST /ww/clip (server.ts): up to 4 s of PCM16 ending 0.2 s after the moment its model
// fired ("wake") or after a score peak that stayed under the cutoff ("near"). A near miss followed by a wake of the
// same bot on the same device within MISSED_MS was most likely the name said once in vain and then again: it is filed
// as a wake. The others are sounds that are not the name.
import { existsSync, mkdirSync, readdirSync, renameSync, rmSync, statSync, utimesSync, writeFileSync } from "node:fs";
import { join } from "node:path";

export type ClipKind = "wake" | "near";
export const CLIP_RATE = 16000;
export const CLIP_MIN_BYTES = CLIP_RATE;            // 0.5 s
export const CLIP_MAX_BYTES = 4 * CLIP_RATE * 2;    // 4 s
export const CLIP_KEEP = 300;                       // per bot and kind; the oldest go first
export const MISSED_MS = 6000;

const AGENT_RE = /^[A-Za-z0-9_-][A-Za-z0-9_.-]{0,63}$/;   // an OpenCode agent name; never "." or ".."

export function wav(pcm: Uint8Array, rate = CLIP_RATE): Buffer {
  const h = Buffer.alloc(44);
  h.write("RIFF", 0, "latin1"); h.writeUInt32LE(36 + pcm.byteLength, 4); h.write("WAVE", 8, "latin1");
  h.write("fmt ", 12, "latin1"); h.writeUInt32LE(16, 16); h.writeUInt16LE(1, 20); h.writeUInt16LE(1, 22);
  h.writeUInt32LE(rate, 24); h.writeUInt32LE(rate * 2, 28); h.writeUInt16LE(2, 32); h.writeUInt16LE(16, 34);
  h.write("data", 36, "latin1"); h.writeUInt32LE(pcm.byteLength, 40);
  return Buffer.concat([h, Buffer.from(pcm.buffer, pcm.byteOffset, pcm.byteLength)]);
}

export class PersonalSamples {
  private lastNear = new Map<string, { bot: string; file: string; at: number }>();   // device -> its last near miss
  readonly dir: string;
  private now: () => number;
  constructor(dir: string, now: () => number = Date.now) { this.dir = dir; this.now = now; }

  botDir(agent: string): string { return join(this.dir, agent); }

  // Stores one clip; returns where it went, or why not.
  add(agent: string, kind: ClipKind, device: string, pcm: Uint8Array): { file: string } | { error: string } {
    if (!AGENT_RE.test(agent)) return { error: "bad bot" };
    if (kind !== "wake" && kind !== "near") return { error: "bad kind" };
    if (pcm.byteLength < CLIP_MIN_BYTES || pcm.byteLength > CLIP_MAX_BYTES || pcm.byteLength % 2) return { error: "bad length" };
    const at = this.now(), dev = device.replace(/[^A-Za-z0-9_-]/g, "").slice(0, 32) || "device";
    const d = join(this.botDir(agent), kind);
    mkdirSync(d, { recursive: true, mode: 0o700 });
    const stem = `${new Date(at).toISOString().replace(/[:.]/g, "-")}-${dev}`;
    let file = join(d, `${stem}.wav`);
    for (let i = 2; existsSync(file); i++) file = join(d, `${stem}-${i}.wav`);   // two clips in one millisecond
    writeFileSync(file, wav(pcm), { mode: 0o600 });
    utimesSync(file, at / 1000, at / 1000);
    const near = this.lastNear.get(device);
    if (kind === "wake" && near && near.bot === agent && at - near.at <= MISSED_MS && existsSync(near.file)) {
      const to = join(this.botDir(agent), "wake", "missed-" + near.file.split("/").at(-1));
      renameSync(near.file, to);
      this.lastNear.delete(device);
    }
    if (kind === "near") this.lastNear.set(device, { bot: agent, file, at });
    this.prune(d);
    return { file };
  }

  private prune(d: string) {
    const files = readdirSync(d).filter(f => f.endsWith(".wav")).map(f => ({ f, t: statSync(join(d, f)).mtimeMs })).sort((a, b) => a.t - b.t);
    for (const x of files.slice(0, Math.max(0, files.length - CLIP_KEEP))) rmSync(join(d, x.f), { force: true });
  }

  // Clips of a bot: how many of each kind, and how many arrived after `since` (ISO time of the bot's newest model).
  count(agent: string, since = ""): { wake: number; near: number; fresh: number } {
    const t = since ? Date.parse(since) : 0;
    const out = { wake: 0, near: 0, fresh: 0 };
    if (!AGENT_RE.test(agent)) return out;
    for (const kind of ["wake", "near"] as const) {
      const d = join(this.botDir(agent), kind);
      if (!existsSync(d)) continue;
      for (const f of readdirSync(d)) {
        if (!f.endsWith(".wav")) continue;
        out[kind]++;
        if (statSync(join(d, f)).mtimeMs > t) out.fresh++;
      }
    }
    return out;
  }
  // The folder a training run gets (--personal), if there is anything in it.
  trainingDir(agent: string): string | null {
    const c = this.count(agent);
    return c.wake + c.near > 0 ? this.botDir(agent) : null;
  }
  drop(agent: string) { if (AGENT_RE.test(agent)) rmSync(this.botDir(agent), { recursive: true, force: true }); }
  dropAll() { rmSync(this.dir, { recursive: true, force: true }); this.lastNear.clear(); }
}
