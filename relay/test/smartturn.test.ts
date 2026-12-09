// The model-based end-of-speech detector (smartturn.ts) with a fake Silero and a fake Smart Turn (fakes.ts), and the
// relay's model holder (turnmodels.ts TurnDetection, downloadModels).
import { createHash } from "node:crypto";
import { existsSync, mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { afterEach, describe, expect, it } from "vitest";
import { defaults } from "../src/config.ts";
import { SmartEndpointer } from "../src/smartturn.ts";
import { downloadModels, TurnDetection, type ModelSpec } from "../src/turnmodels.ts";
import { Endpointer, vadGain, type VadEvent } from "../src/vad.ts";
import { chunkDb, FakeTurnModel, sleep } from "./fakes.ts";
import { frames, silence, talk, tone } from "./fixtures.ts";

const base = defaults("/tmp/x").vad;   // pause 200 ms, cap 2 s, 15 s max, 8 s no speech, 200 ms min speech
const cat = (...parts: Uint8Array[]) => { const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0)); let o = 0; for (const p of parts) { out.set(p, o); o += p.length; } return out; };
const ms = (pcm: Uint8Array) => pcm.length / 32;
const lastSound = (pcm: Uint8Array) => ms(pcm) - 60;   // talk() ends with a 60 ms gap after its last syllable
// A steady mains hum: 50 Hz and harmonics, at a level above the fixed -45 dB threshold.
function hum(len: number, db = -40): Uint8Array {
  const n = Math.round(len * 16), out = new Uint8Array(n * 2), v = new DataView(out.buffer);
  const amp = 10 ** (db / 20) * 32767 * Math.SQRT2 / 1.6;
  for (let i = 0; i < n; i++) { let x = 0; for (let h = 1; h <= 6; h++) x += Math.sin(2 * Math.PI * 50 * h * i / 16000 + h) / h; v.setInt16(i * 2, Math.round(amp * x), true); }
  return out;
}
const mix = (a: Uint8Array, b: Uint8Array) => {
  const out = new Uint8Array(a.length), va = new DataView(a.buffer, a.byteOffset), vb = new DataView(b.buffer, b.byteOffset), vo = new DataView(out.buffer);
  for (let i = 0; i < a.length; i += 2) vo.setInt16(i, Math.max(-32768, Math.min(32767, va.getInt16(i, true) + (i < b.length ? vb.getInt16(i, true) : 0))), true);
  return out;
};

async function run(pcm: Uint8Array, model: FakeTurnModel, over: Partial<typeof base> = {}, frameBytes = 640) {
  const events: [Exclude<VadEvent, null>, number][] = [];
  const d: SmartEndpointer = new SmartEndpointer({ ...base, ...over }, model, ev => events.push([ev, d.audioMs]));
  for (const f of frames(pcm, frameBytes)) { d.push(f); if (d.done) break; }
  for (let i = 0; i < 50 && !d.done; i++) await sleep(1);          // let the queued chunks through the fake models
  return { d, events };
}

describe("SmartEndpointer", () => {
  it("ends right after the pause when Smart Turn says the turn is complete", async () => {
    const m = new FakeTurnModel(), speech = cat(silence(300), talk(1500));
    const { d, events } = await run(cat(speech, silence(3000)), m);
    expect(events.map(e => e[0])).toEqual(["speech_start", "end"]);
    expect(d.by).toBe("smart_turn");
    expect(events[1][1]).toBeGreaterThanOrEqual(lastSound(speech) + 200);
    expect(events[1][1]).toBeLessThanOrEqual(lastSound(speech) + 200 + 64);
    expect(m.turnAudio).toHaveLength(1);
  });

  it("keeps listening through a thinking pause when Smart Turn says not complete, and asks again after the next words", async () => {
    const m = new FakeTurnModel();
    m.complete = (_a, call) => call === 0 ? 0.1 : 0.9;              // "Stell einen Wecker für … ähm …" / "… sieben."
    const first = cat(silence(200), talk(1000)), second = cat(first, silence(1500), talk(800));
    const { d, events } = await run(cat(second, silence(3000)), m);
    expect(events.map(e => e[0])).toEqual(["speech_start", "end"]);
    expect(d.by).toBe("smart_turn");
    expect(events[1][1]).toBeGreaterThan(ms(second));
    expect(d.turnProbs).toEqual([0.1, 0.9]);
    expect(m.turnAudio[1]).toBeGreaterThan(m.turnAudio[0]);         // the second question gets the whole turn so far
  });

  it("ends at maxPauseMs when Smart Turn keeps saying not complete", async () => {
    const m = new FakeTurnModel(); m.complete = () => 0.1;
    const speech = cat(silence(200), talk(1200));
    const { d, events } = await run(cat(speech, silence(4000)), m);
    expect(d.by).toBe("pause_cap");
    expect(events[1][1]).toBeGreaterThanOrEqual(lastSound(speech) + 2000);
    expect(events[1][1]).toBeLessThanOrEqual(lastSound(speech) + 2000 + 64);
  });

  it("reports no speech when nobody talks, and ignores a click", async () => {
    const { d, events } = await run(cat(silence(500), tone(60, -20), silence(9000)), new FakeTurnModel());
    expect(events.map(e => e[0])).toEqual(["no_speech"]);
    expect(Math.abs(events[0][1] - 8000)).toBeLessThan(40);
    expect(d.by).toBe("no_speech");
  });

  it("cuts a turn that runs past maxTurnSeconds", async () => {
    const { d } = await run(cat(silence(100), talk(5000)), new FakeTurnModel(), { maxTurnSeconds: 3 });
    expect(d.done).toBe("max_length");
    expect(Math.abs(d.audioMs - 3000)).toBeLessThan(40);
  });

  it("starts speech on a short, fast question whose syllables have short dips between them", async () => {
    // 64 ms syllables, 64 ms dips: never 200 ms of speech in a row.
    const quick = cat(...Array.from({ length: 6 }, () => cat(tone(64, -20), silence(64))));
    const { events } = await run(cat(silence(300), quick, silence(2000)), new FakeTurnModel());
    expect(events.map(e => e[0])).toEqual(["speech_start", "end"]);
  });

  // Home Assistant counted microVAD's warm-up value (-1) as silence and cut commands short
  // (https://github.com/home-assistant/core/pull/188872): here it is neither speech nor silence.
  describe("warm-up values", () => {
    const warm = (until: number) => (c: Float32Array, n: number) => n * 32 < until ? -1 : chunkDb(c) > -50 ? 0.9 : 0.02;
    it("a -1 during the first 760 ms, or for 800 ms in the middle of speech, does not count as a pause", async () => {
      const speech = talk(2600);
      for (const prob of [warm(760), (c: Float32Array, n: number) => n * 32 >= 600 && n * 32 < 1400 ? -1 : warm(0)(c, n)]) {
        const m = new FakeTurnModel(); m.prob = prob;
        const { d, events } = await run(cat(speech, silence(3000)), m);
        expect(events.map(e => e[0])).toEqual(["speech_start", "end"]);
        expect(events[1][1]).toBeGreaterThanOrEqual(lastSound(speech) + 200);   // were -1 a pause, it would end inside it
        expect(d.by).toBe("smart_turn");
        expect(m.turnAudio).toHaveLength(1);
      }
    });
    it("a -1 does not erase speech already counted, nor a pause already counted", async () => {
      // Chunks 0-9 quiet; 10-14 speech (160 ms); 15-20 -1; 21-22 speech: 224 ms of speech at chunk 22. The voice is
      // quiet (-48 dB, under the energy detector's -45), so only Silero hears it and the -1 chunks are neither.
      const m = new FakeTurnModel();
      m.prob = (c, n) => n >= 15 && n <= 20 ? -1 : chunkDb(c) > -50 ? 0.9 : 0.02;
      const { events } = await run(cat(silence(320), tone(1024, -48), silence(2000)), m);
      expect(events[0]).toEqual(["speech_start", 23 * 32]);
      // Speech in chunks 10-41; a pause in 42-45 (128 ms); -1 in 46-51; pause again: 200 ms reached at chunk 54.
      const p = new FakeTurnModel();
      p.prob = (c, n) => n >= 46 && n <= 51 ? -1 : chunkDb(c) > -50 ? 0.9 : 0.02;
      const r = await run(cat(silence(320), tone(1024, -20), silence(2000)), p);
      expect(r.events[1]).toEqual(["end", 55 * 32]);
    });
    it("a detector stuck at -1 still ends the turn at its limits", async () => {
      const m = new FakeTurnModel(); m.prob = (c, n) => n < 20 && chunkDb(c) > -50 ? 0.9 : -1;
      const { d } = await run(cat(talk(600), silence(4000)), m, { maxTurnSeconds: 3 });
      expect(d.done).toBe("max_length");
      const quiet = new FakeTurnModel(); quiet.prob = () => -1;
      const r = await run(silence(9000), quiet);
      expect(r.d.done).toBe("no_speech");
    });
  });

  // A steady hum that Silero scores as speech kept Home Assistant's Voice Support listening to its 15 s cap
  // (https://github.com/OHF-Voice/app-voice-support/issues/11). The hum is the learned background, so it is quiet.
  describe("steady hum", () => {
    const humAsSpeech = (m: FakeTurnModel) => { m.prob = c => chunkDb(c) > -60 ? 0.7 : 0.02; return m; };   // hum (-40 dB) scores 0.7
    it("a question over a hum still ends right after the speech", async () => {
      const m = humAsSpeech(new FakeTurnModel());
      const words = cat(silence(3000), talk(1500, -18)), pcm = mix(hum(3000 + 1500 + 6000), cat(words, silence(6000)));
      const { d, events } = await run(pcm, m);
      expect(events.map(e => e[0])).toEqual(["speech_start", "end"]);
      expect(d.by).toBe("smart_turn");
      expect(events[1][1]).toBeLessThanOrEqual(lastSound(words) + 200 + 64);
    });
    it("ends at the pause cap, not at maxTurnSeconds, when Smart Turn says not complete", async () => {
      const m = humAsSpeech(new FakeTurnModel()); m.complete = () => 0.2;
      const words = cat(silence(3000), talk(1500, -18)), pcm = mix(hum(3000 + 1500 + 6000), cat(words, silence(6000)));
      const { d } = await run(pcm, m);
      expect(d.by).toBe("pause_cap");
      expect(d.audioMs).toBeLessThanOrEqual(lastSound(words) + 2000 + 64);
    });
    it("a hum alone is not speech", async () => {
      const { events } = await run(hum(9000), humAsSpeech(new FakeTurnModel()));
      expect(events.map(e => e[0])).toEqual(["no_speech"]);
    });
    it("a hum louder than the speech threshold from the first chunk is learned, not taken for speech", async () => {
      const { events } = await run(cat(hum(4000, -30), mix(hum(9000, -30), cat(talk(1500, -12), silence(7500)))), humAsSpeech(new FakeTurnModel()));
      expect(events.map(e => e[0])).toEqual(["speech_start", "end"]);
    });
  });

  // Speech when either detector hears it (Home Assistant measured Silero hearing a child's clear commands as 0.3 s of
  // speech, voice/vad.py), with the wake word's audio warming Silero and setting the level its copy is raised to.
  describe("quiet voices and children", () => {
  it("raises a quiet wake word for the detector, never lowers a loud one, and caps the gain", () => {
    expect(vadGain(talk(800, -10))).toBe(1);
    expect(vadGain(tone(800, -42))).toBeCloseTo(10 ** (12 / 20), 1);
    expect(vadGain(tone(800, -70))).toBe(16);
    expect(vadGain(new Uint8Array(0))).toBe(1);
  });
    const warmRun = async (warm: Uint8Array, pcm: Uint8Array, model: FakeTurnModel, gain: number) => {
      const events: [Exclude<VadEvent, null>, number][] = [];
      const d: SmartEndpointer = new SmartEndpointer(base, model, ev => events.push([ev, d.audioMs]));
      d.warm(warm, gain);
      for (const f of frames(pcm)) { d.push(f); if (d.done) break; }
      for (let i = 0; i < 50 && !d.done; i++) await sleep(1);
      return { d, events };
    };
    // A Silero that hears level: speech only above -40 dBFS.
    const levelSilero = () => { const m = new FakeTurnModel(); m.prob = c => chunkDb(c) > -40 ? 0.9 : 0.02; return m; };

    it("a voice far below the energy floor is heard once Silero gets it at the wake word's gain", async () => {
      const words = cat(silence(300), talk(1500, -55)), pcm = cat(words, silence(8000));
      expect((await run(pcm, levelSilero())).events.map(e => e[0])).toEqual(["no_speech"]);   // cold, as it came: nothing
      const wakeWord = talk(1000, -55);
      const { d, events } = await warmRun(wakeWord, pcm, levelSilero(), vadGain(wakeWord));
      expect(events.map(e => e[0])).toEqual(["speech_start", "end"]);
      expect(d.by).toBe("smart_turn");
      expect(events[1][1]).toBeLessThanOrEqual(lastSound(words) + 200 + 64);
    });
    it("a child's voice that Silero scores low but the energy detector hears starts and ends the turn", async () => {
      const m = new FakeTurnModel(); m.prob = c => chunkDb(c) > -50 ? 0.3 : 0.02;   // never above speechThreshold
      const words = cat(silence(300), talk(1500, -22)), pcm = cat(words, silence(3000));
      const { d, events } = await run(pcm, m);
      expect(events.map(e => e[0])).toEqual(["speech_start", "end"]);
      expect(d.by).toBe("smart_turn");
      expect(events[0][1]).toBeLessThanOrEqual(300 + 400);
    });
    it("loud sounds Silero is sure are not speech (a clatter, music) do not count", async () => {
      const m = new FakeTurnModel(); m.prob = () => 0.02;
      expect((await run(cat(talk(3000, -15), silence(6000)), m)).events.map(e => e[0])).toEqual(["no_speech"]);
    });
    it("a hum Silero scores as speech still is not, over a warm start", async () => {
      const m = new FakeTurnModel(); m.prob = c => chunkDb(c) > -60 ? 0.7 : 0.02;
      const { events } = await warmRun(hum(1200), hum(9000), m, 4);
      expect(events.map(e => e[0])).toEqual(["no_speech"]);
    });
    it("warm: Silero has heard the wake word, and its first SETTLE_MS do not start the command", async () => {
      // A Silero that scores the first 20 chunks it ever hears 0.4 (cold) and is sure after that.
      const coldSilero = () => { const m = new FakeTurnModel(); m.prob = (c, n) => n < 20 ? (chunkDb(c) > -50 ? 0.4 : 0.02) : chunkDb(c) > -50 ? 0.9 : 0.02; return m; };
      const words = cat(talk(1200, -48), silence(3000));                // the command straight after the wake word, quiet
      const cold = await run(words, coldSilero());
      const warm = await warmRun(talk(1000, -48), words, coldSilero(), 1);
      expect(warm.events[0][0]).toBe("speech_start");
      expect(warm.events[0][1]).toBeLessThan(cold.events[0][1]);
      expect(warm.events[0][1]).toBeGreaterThanOrEqual(200 + 192);       // settle (6 chunks) and 200 ms of speech
    });
  });

  it("falls back to the energy detector when Silero fails during the turn", async () => {
    const m = new FakeTurnModel(); m.failVadAfter = 20;
    const speech = cat(silence(200), talk(1500));
    const { d, events } = await run(cat(speech, silence(3000)), m);
    expect(d.failed).toBe("vad failed");
    expect(events.map(e => e[0])).toEqual(["speech_start", "end"]);
    expect(d.by).toBe("silence");                                     // the energy detector's 700 ms
    expect(events[1][1]).toBeGreaterThanOrEqual(lastSound(speech) + 700);
  });

  it("falls back to the energy detector when Smart Turn fails", async () => {
    const m = new FakeTurnModel(); m.failTurn = true;
    const speech = cat(silence(200), talk(1500));
    const { d } = await run(cat(speech, silence(3000)), m);
    expect(d.failed).toBe("turn failed");
    expect(d.done).toBe("end");
    expect(d.by).toBe("silence");
  });

  it("two devices share one model and keep their own state", async () => {
    const m = new FakeTurnModel(), seen: number[][] = [[], []];
    const view = (k: number) => ({ vad: (i: Float32Array, s: Float32Array) => { seen[k].push(s[0]); return m.vad(i, s); }, turn: (a: Float32Array) => m.turn(a) });
    const a = new SmartEndpointer(base, view(0), () => {}), b = new SmartEndpointer(base, view(1), () => {});
    const fa = frames(cat(silence(200), talk(1000), silence(2000))), fb = frames(cat(silence(600), talk(1400), silence(2000)));
    for (let i = 0; i < Math.max(fa.length, fb.length); i++) { if (fa[i]) a.push(fa[i]); if (fb[i]) b.push(fb[i]); if (i % 7 === 0) await sleep(0); }
    for (let i = 0; i < 50 && !(a.done && b.done); i++) await sleep(1);
    expect([a.by, b.by]).toEqual(["smart_turn", "smart_turn"]);
    expect(b.audioMs - a.audioMs).toBeGreaterThan(600);              // each ended after its own speech
    // Each stream's chunk count (state[0]) ran 0, 1, 2 ... on its own, however the calls interleaved.
    for (const s of seen) expect(s).toEqual(s.map((_, i) => i));
    expect(seen[0].length).toBeGreaterThan(30);
  });

  it("handles odd frame sizes the same", async () => {
    const pcm = cat(silence(300), talk(1000), silence(2000));
    const one = await run(pcm, new FakeTurnModel()), two = await run(pcm, new FakeTurnModel(), {}, 333);
    expect(two.events).toEqual(one.events);
  });
});

describe("TurnDetection", () => {
  const logs: Record<string, unknown>[] = [], log = (e: object) => logs.push(e as Record<string, unknown>);
  afterEach(() => { logs.length = 0; });

  it("uses the energy detector until the models are loaded, and the models after", async () => {
    let release!: () => void;
    const m = new FakeTurnModel();
    const td = new TurnDetection(base, "/nowhere", log, () => new Promise(r => { release = () => r(m); }));
    const started = td.start();
    expect(td.create(() => {})).toBeInstanceOf(Endpointer);
    release(); await started;
    expect(td.create(() => {})).toBeInstanceOf(SmartEndpointer);
    expect(logs).toContainEqual(expect.objectContaining({ ev: "vad_engine", engine: "smart" }));
  });
  it("uses the energy detector when the models are missing, and says why", async () => {
    const td = new TurnDetection(base, "/nowhere", log, () => Promise.reject(new Error("silero_vad.onnx is missing (run scripts/install.sh)")));
    await td.start();
    expect(td.create(() => {})).toBeInstanceOf(Endpointer);
    expect(logs).toContainEqual({ ev: "vad_engine", engine: "energy", why: "silero_vad.onnx is missing (run scripts/install.sh)" });
  });
  it("does not load the models with vad.engine energy", async () => {
    let loads = 0;
    const td = new TurnDetection({ ...base, engine: "energy" }, "/nowhere", log, async () => { loads++; return new FakeTurnModel(); });
    await td.start();
    expect(loads).toBe(0);
    expect(td.create(() => {})).toBeInstanceOf(Endpointer);
  });
  it("goes back to the energy detector when a model worker dies", async () => {
    const m = Object.assign(new FakeTurnModel(), { dead: null as string | null, close: async () => {} });
    const td = new TurnDetection(base, "/nowhere", log, async () => m);
    await td.start();
    m.dead = "worker exited (1)";
    expect(td.create(() => {})).toBeInstanceOf(Endpointer);
    expect(logs).toContainEqual({ ev: "vad_engine", engine: "energy", why: "worker exited (1)" });
  });
});

describe("downloadModels", () => {
  let dir = "";
  afterEach(() => { if (dir) rmSync(dir, { recursive: true, force: true }); });
  const body = new TextEncoder().encode("not really a model");
  const spec = (sha: string): Record<string, ModelSpec> => ({ x: { file: "x.onnx", url: "https://example.invalid/x.onnx", sha256: sha, bytes: body.length, licence: "MIT", source: "test" } });
  const fakeFetch = (calls: string[]) => (async (url: string) => { calls.push(url); return new Response(body); }) as unknown as typeof fetch;

  it("downloads a model, checks its SHA-256, and skips it the next time", async () => {
    dir = mkdtempSync(join(tmpdir(), "models-"));
    const sha = createHash("sha256").update(body).digest("hex"), calls: string[] = [];
    expect(await downloadModels(dir, fakeFetch(calls), spec(sha))).toEqual([`x.onnx: downloaded (${body.length} bytes)`]);
    expect(readFileSync(join(dir, "x.onnx"))).toEqual(Buffer.from(body));
    expect(await downloadModels(dir, fakeFetch(calls), spec(sha))).toEqual(["x.onnx: present"]);
    expect(calls).toHaveLength(1);
  });
  it("refuses a download whose SHA-256 does not match and leaves no file", async () => {
    dir = mkdtempSync(join(tmpdir(), "models-"));
    await expect(downloadModels(dir, fakeFetch([]), spec("0".repeat(64)))).rejects.toThrow(/does not match/);
    expect(existsSync(join(dir, "x.onnx"))).toBe(false);
    expect(existsSync(join(dir, "x.onnx.part"))).toBe(false);
  });
});
