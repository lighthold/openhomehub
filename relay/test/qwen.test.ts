// The Qwen engine (qwen.ts) against a fake helper over stdio (fake-qwend.ts): streaming, one sentence at a time with
// the first-chunk clock starting when the helper starts on it, cancel, crashes, and two devices on two helpers. The
// real helper (qwend/qwend.py) needs the model; scripts/tts-bench.ts measures it.
import { mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { afterEach, describe, expect, it } from "vitest";
import { QwenEngine, QwenHelper, rateInstruct } from "../src/qwen.ts";
import type { SpeakReq } from "../src/tts.ts";
import { sleep } from "./fakes.ts";

const HELPER = [process.execPath, resolve(import.meta.dirname, "fake-qwend.ts")];
let closers: { close(): void }[] = [], dirs: string[] = [];
const ENV = ["FAKE_QWEND_READY_MS", "FAKE_QWEND_CHUNKS", "FAKE_QWEND_CHUNK_MS", "FAKE_QWEND_LOG", "FAKE_QWEND_BOOM"];
afterEach(() => {
  for (const c of closers) c.close(); closers = [];
  for (const d of dirs) rmSync(d, { recursive: true, force: true }); dirs = [];
  for (const k of ENV) delete process.env[k];
});
const helper = async (log: (e: object) => void = () => {}) => { const h = new QwenHelper(HELPER, log); closers.push(h); await h.start(); return h; };
const job = (text: string, speaker = "eric") => ({ text, lang: "de" as const, speaker, instruct: "" });
const req = (key: string, text: string, signal?: AbortSignal): SpeakReq => ({ key, text, lang: "de", engine: "qwen", voice: "Anna", speaker: "eric", rate: 0, signal });

describe("qwen helper", () => {
  it("is ready after the helper's ready frame and streams each sentence in pieces before it ends", async () => {
    process.env.FAKE_QWEND_CHUNK_MS = "30";
    const h = await helper();
    expect(h.ready).toBe(true);
    const at: number[] = [], pieces: number[] = [];
    let ended = 0;
    const t0 = Date.now();
    await h.stream(job("Hallo."), c => { at.push(Date.now() - t0); pieces.push(c[0]); expect(c.byteLength).toBe(12); }, () => {}).then(() => { ended = Date.now() - t0; });
    expect(pieces).toEqual([1, 2, 3]);
    expect(at[0]).toBeLessThan(ended - 40);                          // the first piece came well before the end
  });
  it("runs sentences one after another; onStart fires when the helper starts on each", async () => {
    process.env.FAKE_QWEND_CHUNK_MS = "25";
    const dir = mkdtempSync(join(tmpdir(), "qwen-test-")); dirs.push(dir);
    process.env.FAKE_QWEND_LOG = join(dir, "jobs.log");
    const h = await helper();
    const started: string[] = [], order: string[] = [];
    const a = h.stream(job("Eins."), () => order.push("a"), () => started.push("a"));
    const b = h.stream(job("Zwei.", "ryan"), () => order.push("b"), () => started.push("b"));
    await sleep(5);
    expect(started).toEqual(["a"]);                                   // b waits in the relay, not in the helper
    await Promise.all([a, b]);
    expect(started).toEqual(["a", "b"]);
    expect(order).toEqual(["a", "a", "a", "b", "b", "b"]);
    const jobs = readFileSync(join(dir, "jobs.log"), "utf8").trim().split("\n").map(l => JSON.parse(l));
    expect(jobs.map(j => [j.text, j.lang, j.speaker])).toEqual([["Eins.", "de", "eric"], ["Zwei.", "de", "ryan"]]);
  });
  it("a tap cancels the running sentence and drops a queued one; the next sentence still works", async () => {
    process.env.FAKE_QWEND_CHUNK_MS = "30";
    const h = await helper();
    const ac = new AbortController(), got: number[] = [];
    const a = h.stream(job("Lang."), c => got.push(c[0]), () => {}, ac.signal);
    const queued = h.stream(job("Danach."), () => {}, () => {}, ac.signal);
    await sleep(45);
    ac.abort(new Error("tap"));
    await expect(a).rejects.toThrow("tap");
    await expect(queued).rejects.toThrow("tap");
    expect(got.length).toBeLessThan(3);
    const more: number[] = [];
    await h.stream(job("Weiter."), c => more.push(c[0]), () => {});
    expect(more).toEqual([1, 2, 3]);
  });
  it("an unknown speaker fails that sentence only", async () => {
    const h = await helper();
    await expect(h.stream(job("x", "nobody"), () => {}, () => {})).rejects.toThrow(/sentence failed/);
    await h.stream(job("ok"), () => {}, () => {});
  });
  it("a crashed helper fails its sentences, comes back, and is given up after three crashes in a minute", async () => {
    const logs: object[] = [];
    const h = await helper(e => logs.push(e));
    for (let i = 0; i < 2; i++) {
      await expect(h.stream(job("crash"), () => {}, () => {})).rejects.toThrow(/qwen helper exited 5/);
      expect(h.ready).toBe(false);
      await expect(h.stream(job("ok"), () => {}, () => {})).rejects.toThrow(/not ready/);   // the macOS voice speaks this one
      for (let t = 0; !h.ready && t < 200; t++) await sleep(10);       // restarted in the background after a second
      expect(h.ready).toBe(true);
    }
    await expect(h.stream(job("crash"), () => {}, () => {})).rejects.toThrow();
    expect(h.failed).toBe(true);
    expect(logs).toContainEqual({ ev: "qwen_exit", why: "exited 5", failed: true });
  });
  it("a helper that dies before it is ready fails to start", async () => {
    process.env.FAKE_QWEND_BOOM = "1";
    const h = new QwenHelper(HELPER); closers.push(h);
    await expect(h.start()).rejects.toThrow(/exited 3 while starting/);
  });
});

describe("qwen engine", () => {
  it("two devices speak at the same time on two helpers", async () => {
    process.env.FAKE_QWEND_CHUNK_MS = "40";
    const e = new QwenEngine([new QwenHelper(HELPER), new QwenHelper(HELPER)]); closers.push(e);
    expect(e.ready()).toBe(false);                                    // the first call starts the helpers
    await e.start();
    expect(e.ready()).toBe(true);
    const t0 = Date.now(), first: Record<string, number> = {};
    await Promise.all(["kitchen", "kids"].map(k => e.stream(req(k, "Hallo."), () => { first[k] ??= Date.now() - t0; }, () => {})));
    expect(Math.max(first.kitchen, first.kids)).toBeLessThan(80);      // neither waited for the other's sentence
    expect(e.lanes.busy()).toEqual([0, 0]);
  });
  it("one shared helper makes the second device wait for the first one's sentence", async () => {
    process.env.FAKE_QWEND_CHUNK_MS = "40";
    const e = new QwenEngine([new QwenHelper(HELPER)]); closers.push(e);
    await e.start();
    const t0 = Date.now(), first: Record<string, number> = {};
    await Promise.all(["kitchen", "kids"].map(k => e.stream(req(k, "Hallo."), () => { first[k] ??= Date.now() - t0; }, () => {})));
    expect(Math.max(first.kitchen, first.kids)).toBeGreaterThan(140);
  });
  it("the speaking rate becomes a style instruction for the 1.7B model only", async () => {
    expect([0, 185, 150, 120, 220, 260].map(rateInstruct)).toEqual(["", "", "Speak slowly.", "Speak very slowly.", "Speak quickly.", "Speak very fast."]);
    const dir = mkdtempSync(join(tmpdir(), "qwen-test-")); dirs.push(dir);
    process.env.FAKE_QWEND_LOG = join(dir, "jobs.log");
    for (const instructs of [false, true]) {
      const e = new QwenEngine([new QwenHelper(HELPER)], instructs); closers.push(e);
      await e.start();
      await e.stream({ ...req("k", "Hallo."), rate: 150 }, () => {}, () => {});
    }
    const jobs = readFileSync(join(dir, "jobs.log"), "utf8").trim().split("\n").map(l => JSON.parse(l));
    expect(jobs.map(j => j.instruct)).toEqual(["", "Speak slowly."]);
  });
});
