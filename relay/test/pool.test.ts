// The speech helper pools (pool.ts, stt.ts SttPool, tts.ts AutoTts): two devices speaking at once must not wait for each
// other. Each fake helper works like the real one: Hex takes one transcription at a time and refuses a second one at the
// same time (429 "queue-full"); the speech helper renders one sentence after another.
import { mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { afterEach, describe, expect, it } from "vitest";
import { Lanes, poolSize } from "../src/pool.ts";
import { SttPool, type Helper } from "../src/stt.ts";
import { AutoTts, type Synthesizer } from "../src/tts.ts";
import { sleep } from "./fakes.ts";

const HELPER = [process.execPath, resolve(import.meta.dirname, "fake-speechd.ts")];
let closers: { close(): unknown }[] = [];
afterEach(async () => { for (const c of closers) await c.close(); closers = []; delete process.env.FAKE_SPEECHD_MS; });

// A Hex helper: ms per transcription, refuses a second one while busy, and a cancelled one closes it (as the SDK does).
class FakeHex implements Helper {
  busy = false; up = false; starts = 0; calls = 0; ms: number;
  constructor(ms = 60) { this.ms = ms; }
  async start() { this.starts++; await sleep(5); this.up = true; }
  running() { return this.up; }
  async transcribe(wav: Uint8Array, signal?: AbortSignal) {
    if (!this.up) await this.start();
    if (this.busy) throw Object.assign(new Error("HEX rejected the request: queue-full"), { status: 429 });
    this.busy = true; this.calls++;
    try {
      await new Promise<void>((res, rej) => {
        const t = setTimeout(res, this.ms);
        signal?.addEventListener("abort", () => { clearTimeout(t); this.up = false; rej(signal.reason); }, { once: true });
      });
      return `text ${wav.length}`;
    } finally { this.busy = false; }
  }
  async close() { this.up = false; }
}
const timed = async <T>(p: Promise<T>) => { const t0 = performance.now(); await p; return performance.now() - t0; };

describe("helper lanes", () => {
  it("exclusive: a request takes a free helper, else waits for the first to come free, in order", async () => {
    const lanes = new Lanes(["a", "b"], true);
    const x = await lanes.acquire("kitchen"), y = await lanes.acquire("kids");
    expect([x.worker, y.worker]).toEqual(["a", "b"]);
    const order: string[] = [];
    const w1 = lanes.acquire("kitchen").then(l => { order.push("kitchen:" + l.worker); return l; });
    const w2 = lanes.acquire("kids").then(l => { order.push("kids:" + l.worker); return l; });
    await sleep(5);
    expect(order).toEqual([]);
    y.release(); (await w1).release();
    x.release(); await w2;
    expect(order).toEqual(["kitchen:b", "kids:b"]);
  });
  it("exclusive: a request cancelled while waiting leaves the queue", async () => {
    const lanes = new Lanes(["a"], true), held = await lanes.acquire("kitchen"), ac = new AbortController();
    const waiting = lanes.acquire("kids", ac.signal);
    ac.abort(new Error("tap"));
    await expect(waiting).rejects.toThrow("tap");
    held.release();
    expect((await lanes.acquire("office")).worker).toBe("a");
  });
  it("shared: a device's requests stay on its helper, another device gets an idle one", async () => {
    const lanes = new Lanes(["a", "b"], false);
    const k1 = await lanes.acquire("kitchen"), k2 = await lanes.acquire("kitchen"), d1 = await lanes.acquire("kids");
    expect([k1.worker, k2.worker, d1.worker]).toEqual(["a", "a", "b"]);
    expect(lanes.busy()).toEqual([2, 1]);
    const o = await lanes.acquire("office");                         // all busy: the least busy one
    expect(o.worker).toBe("b");
  });
  it("one helper per device, at most 4, unless set", () => {
    expect([poolSize(0, 1), poolSize(0, 2), poolSize(0, 7), poolSize(3, 1)]).toEqual([1, 2, 4, 3]);
  });
});

describe("speech to text pool", () => {
  it("two devices transcribe at the same time on two helpers, no slower than one alone", async () => {
    const pool = new SttPool([new FakeHex(), new FakeHex()]); closers.push(pool);
    await pool.start();
    const kitchen = pool.forDevice("kitchen"), kids = pool.forDevice("kids");
    const alone = await timed(kitchen.transcribe(new Uint8Array(10)));
    const t0 = performance.now();
    const [a, b] = await Promise.all([timed(kitchen.transcribe(new Uint8Array(10))), timed(kids.transcribe(new Uint8Array(20)))]);
    const both = performance.now() - t0;
    expect(Math.max(a, b)).toBeLessThan(alone * 1.1 + 15);           // 10 % plus timer jitter
    expect(both).toBeLessThan(alone * 1.5);
  });
  it("one helper: the second device waits instead of getting Hex's queue-full", async () => {
    const hex = new FakeHex(40), pool = new SttPool([hex]); closers.push(pool);
    const r = await Promise.all([pool.transcribe("kitchen", new Uint8Array(1)), pool.transcribe("kids", new Uint8Array(2))]);
    expect(r).toEqual(["text 1", "text 2"]);
    expect(hex.calls).toBe(2);
  });
  it("a cancelled transcription closes only its helper, which is started again in the background", async () => {
    const a = new FakeHex(200), b = new FakeHex(30), pool = new SttPool([a, b]); closers.push(pool);
    await pool.start();
    const ac = new AbortController();
    const kitchen = pool.transcribe("kitchen", new Uint8Array(1), ac.signal);
    const kids = pool.transcribe("kids", new Uint8Array(2));
    await sleep(10); ac.abort(new Error("tap"));
    await expect(kitchen).rejects.toThrow("tap");
    expect(await kids).toBe("text 2");
    await sleep(20);
    expect(a.starts).toBe(2);                                         // warm again for the next question
    expect(a.running()).toBe(true);
  });
});

describe("voice pool", () => {
  const settings = () => ({ voices: { de: "Anna", en: "Samantha" }, rate: 0 });
  class NoSay implements Synthesizer { async synth(): Promise<Uint8Array> { throw new Error("say must not be used"); } }
  async function ready(helpers: number) {
    process.env.FAKE_SPEECHD_MS = "80";                               // each sentence takes 80 ms, one after another per helper
    const tts = new AutoTts(settings, () => {}, new NoSay()); closers.push(tts);
    expect(await tts.useSpeechd(HELPER, helpers)).toBe(true);
    return tts;
  }
  it("two devices speak at the same time on two helpers, no slower than one alone", async () => {
    const tts = await ready(2);
    const kitchen = tts.forDevice("kitchen", settings), kids = tts.forDevice("kids", settings);
    const alone = [];
    for (let i = 0; i < 3; i++) alone.push(await timed(kitchen.synth("Hallo.", "de")));
    const base = Math.min(...alone);
    const both = await Promise.all([timed(kitchen.synth("Es ist halb acht.", "de")), timed(kids.synth("Das Essen ist fertig.", "de"))]);
    expect(Math.max(...both)).toBeLessThan(base * 1.1 + 15);
  });
  it("with one helper the second device waits a whole sentence (why there is a pool)", async () => {
    const tts = await ready(1);
    const kitchen = tts.forDevice("kitchen", settings), kids = tts.forDevice("kids", settings);
    await kitchen.synth("Hallo.", "de");
    const both = await Promise.all([timed(kitchen.synth("Eins.", "de")), timed(kids.synth("Zwei.", "de"))]);
    expect(Math.max(...both)).toBeGreaterThan(150);
  });
  it("each device speaks with its own voice and rate", async () => {
    const dir = mkdtempSync(join(tmpdir(), "pool-test-")), file = join(dir, "jobs.log");
    process.env.FAKE_SPEECHD_LOG = file;
    try {
      const tts = await ready(2);
      await Promise.all([tts.forDevice("kids", () => ({ voices: { de: "Petra", en: "Daniel" }, rate: 220 })).synth("Hallo Kinder.", "de"),
                         tts.forDevice("kitchen", settings).synth("Hi kitchen.", "en")]);
      const jobs = readFileSync(file, "utf8").trim().split("\n").map(l => JSON.parse(l)).filter(j => j.text !== ".");
      expect(jobs.map(j => [j.text, j.voice, j.rate]).sort()).toEqual([["Hallo Kinder.", "Petra", 220], ["Hi kitchen.", "Samantha", 0]]);
    } finally { delete process.env.FAKE_SPEECHD_LOG; rmSync(dir, { recursive: true, force: true }); }
  });
});
