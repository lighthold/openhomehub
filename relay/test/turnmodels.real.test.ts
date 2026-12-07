// The real models in their worker threads (turnmodels.ts, turn-worker.ts), when they are installed: skipped otherwise.
// Models: OPENHOMEHUB_MODELS, else <OPENHOMEHUB_DATA or ~/Library/Application Support/openhomehub>/models (scripts/install.sh).
// The spoken question is made with macOS `say` at test time; nothing is recorded or kept.
import { execFileSync } from "node:child_process";
import { existsSync, mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { defaults } from "../src/config.ts";
import { defaultDataDir, envVar } from "../src/names.ts";
import { SmartEndpointer } from "../src/smartturn.ts";
import { MODELS, WorkerModels } from "../src/turnmodels.ts";
import { frames } from "./fixtures.ts";
import { sleep } from "./fakes.ts";

const DIR = envVar("MODELS") || join(envVar("DATA") || defaultDataDir(), "models");
const have = Object.values(MODELS).every(m => existsSync(join(DIR, m.file)));
const haveSay = process.platform === "darwin" && existsSync("/usr/bin/say");

describe.skipIf(!have)("the installed models", () => {
  let models: WorkerModels;
  beforeAll(async () => { models = await WorkerModels.start(DIR); });
  afterAll(async () => { await models?.close(); });

  it("Smart Turn gives the reference implementation's answer", async () => {
    // The same signal as test/mel.test.ts "short"; Python (transformers + onnxruntime) gives 0.027008.
    const x = new Float32Array(32000);
    for (let i = 0; i < 24000; i++) x[i] = 0.3 * Math.sin(2 * Math.PI * 220 * i / 16000) + 0.1 * Math.sin(2 * Math.PI * 1375 * i / 16000 + 0.5);
    expect(await models.turn(x)).toBeCloseTo(0.027008, 4);
  });

  it("Silero hears silence as silence", async () => {
    const r = await models.vad(new Float32Array(576), new Float32Array(256));
    expect(r.prob).toBeLessThan(0.1);
    expect(r.state).toHaveLength(256);
  });

  describe.skipIf(!haveSay)("a spoken question", () => {
    let pcm: Int16Array;
    beforeAll(() => {
      const dir = mkdtempSync(join(tmpdir(), "turn-real-")), f = join(dir, "q.wav");
      execFileSync("say", ["-v", "Samantha", "-o", f, "--file-format=WAVE", "--data-format=LEI16@16000", "What is the capital of Australia?"]);
      const b = readFileSync(f), d = b.indexOf("data");
      pcm = new Int16Array(b.buffer.slice(b.byteOffset + d + 8, b.byteOffset + d + 8 + b.readUInt32LE(d + 4)));
      rmSync(dir, { recursive: true, force: true });
    });
    // The question at -26 dBFS after 0.5 s, then 5 s more, over a steady 50 Hz hum at -40 dBFS (or none).
    const scene = (humDb: number | null) => {
      const lead = 8000, n = lead + pcm.length + 80000, out = new Int16Array(n);
      let rms = 0; for (const v of pcm) rms += v * v; const g = 10 ** (-26 / 20) * 32768 / Math.sqrt(rms / pcm.length) * 0.7;
      for (let i = 0; i < n; i++) {
        let v = i >= lead && i < lead + pcm.length ? pcm[i - lead] * g : 0;
        if (humDb !== null) { let h = 0; for (let k = 1; k <= 10; k++) h += Math.sin(2 * Math.PI * 50 * k * i / 16000 + k) / k; v += h * 10 ** (humDb / 20) * 32768 / 1.25; }
        out[i] = Math.max(-32768, Math.min(32767, Math.round(v)));
      }
      return { bytes: new Uint8Array(out.buffer), speechEndMs: (lead + pcm.length) / 16 };
    };
    const run = async (bytes: Uint8Array) => {
      const d: SmartEndpointer = new SmartEndpointer(defaults("/tmp/x").vad, models, () => {});
      for (const f of frames(bytes)) { d.push(f); if (d.done) break; }
      for (let i = 0; i < 300 && !d.done; i++) await sleep(10);
      return d;
    };
    for (const hum of [null, -40]) {
      it(`ends within the pause cap after the question${hum ? ", over a steady hum" : ""}`, async () => {
        const s = scene(hum), d = await run(s.bytes);
        expect(d.done).toBe("end");
        expect(["smart_turn", "pause_cap"]).toContain(d.by);
        expect(d.audioMs).toBeLessThan(s.speechEndMs + 2100);
      });
    }
    it("two devices at once each end their own turn", async () => {
      const a = scene(null), b = scene(-40);
      const [da, db] = await Promise.all([run(a.bytes), run(b.bytes)]);
      expect([da.done, db.done]).toEqual(["end", "end"]);
    });
  });
});
