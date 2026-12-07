// The speech helper client (tts.ts SpeechdTts) against a fake helper over stdio, the fallback to `say`, and the voice
// list parser. The real helper (speechd/speechd.swift) needs macOS and swiftc; the smoke test uses it.
import { mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { afterEach, describe, expect, it } from "vitest";
import { AutoTts, parseVoiceList, speechdBinary, SpeechdTts, type Synthesizer } from "../src/tts.ts";

const HELPER = [process.execPath, resolve(import.meta.dirname, "fake-speechd.ts")];
let dirs: string[] = [], closers: { close(): void }[] = [];
afterEach(() => { for (const c of closers) c.close(); closers = []; for (const d of dirs) rmSync(d, { recursive: true, force: true }); dirs = []; });
const settings = () => ({ voices: { de: "Anna", en: "Samantha" }, rate: 0 });

describe("speech helper client", () => {
  it("sends one job per line and joins each job's frames, in order", async () => {
    const dir = mkdtempSync(join(tmpdir(), "tts-test-")); dirs.push(dir);
    const log = join(dir, "jobs.log");
    process.env.FAKE_SPEECHD_LOG = log;
    const s = new SpeechdTts(HELPER, () => ({ voices: { de: "Anna", en: "Samantha" }, rate: 150 })); closers.push(s);
    const [a, b] = await Promise.all([s.synth("Hallo.", "de"), s.synth("Hello there.", "en")]);
    delete process.env.FAKE_SPEECHD_LOG;
    expect(a.length).toBe(6 * 2 + 2);
    expect(b.length).toBe(12 * 2 + 2);
    expect([...a.subarray(0, 2), ...a.subarray(-2)]).toEqual([7, 7, 9, 9]);
    const jobs = readFileSync(log, "utf8").trim().split("\n").map(l => JSON.parse(l));
    expect(jobs.map(j => [j.text, j.voice, j.rate])).toEqual([["Hallo.", "Anna", 150], ["Hello there.", "Samantha", 150]]);
  });
  it("an unknown voice fails that job only; an aborted job is dropped", async () => {
    let voice = "Nobody";
    const s = new SpeechdTts(HELPER, () => ({ voices: { de: voice, en: "Samantha" }, rate: 0 })); closers.push(s);
    await expect(s.synth("x", "de")).rejects.toThrow(/unknown voice/);
    voice = "Anna";
    const ac = new AbortController();
    const p = s.synth("dropped", "de", ac.signal);
    ac.abort(new Error("tap"));
    await expect(p).rejects.toThrow("tap");
    expect((await s.synth("still here", "de")).length).toBe(22);
  });
  it("a crashed helper fails its jobs, starts again, and is given up after three crashes in a minute", async () => {
    const s = new SpeechdTts(HELPER, settings); closers.push(s);
    for (let i = 0; i < 2; i++) {
      await expect(s.synth("crash", "de")).rejects.toThrow(/speechd exited/);
      expect((await s.synth("ok", "de")).length).toBe(6);
    }
    await expect(s.synth("crash", "de")).rejects.toThrow();
    expect(s.failed).toBe(true);
  });
});

describe("engine choice", () => {
  class FakeSay implements Synthesizer { calls: string[] = []; async synth(t: string) { this.calls.push(t); return new Uint8Array(4); } close() {} }
  it("uses say until the helper is ready, then the helper, and say again if it fails", async () => {
    const say = new FakeSay(), logs: object[] = [];
    const tts = new AutoTts(settings, e => logs.push(e), say); closers.push(tts);
    await tts.synth("before", "de");
    expect(say.calls).toEqual(["before"]);
    expect(await tts.useSpeechd(HELPER)).toBe(true);
    expect(tts.macos()).toBe("speechd");
    expect((await tts.synth("fast", "de")).length).toBe(10);
    expect(say.calls).toEqual(["before"]);
    for (let i = 0; i < 3; i++) await tts.synth("crash", "de");     // each crash falls back to say for that sentence
    expect(tts.macos()).toBe("say");
    expect(say.calls.slice(1)).toEqual(["crash", "crash", "crash"]);
    expect(logs).toContainEqual(expect.objectContaining({ ev: "tts_engine", engine: "speechd" }));
  });
  it("stays on say without a helper", async () => {
    const tts = new AutoTts(settings, () => {}, new FakeSay()); closers.push(tts);
    expect(await tts.useSpeechd(null)).toBe(false);
    expect(await tts.useSpeechd(["/nonexistent/speechd"])).toBe(false);
    expect(tts.macos()).toBe("say");
  });
  it("names the helper binary by its source, so a changed source is built again", () => {
    expect(speechdBinary("/bin-dir")).toMatch(/^\/bin-dir\/speechd-[0-9a-f]{10}$/);
  });
});

describe("voice list", () => {
  it("parses say -v '?', names with spaces and parentheses included", () => {
    const out = "Anna                de_DE    # Hallo! Ich heiße Anna.\nAlice (Italienisch (Italien)) it_IT    # Ciao!\nSamantha            en_US    # Hello! My name is Samantha.\n";
    expect(parseVoiceList(out)).toEqual([{ name: "Anna", locale: "de_DE" }, { name: "Alice (Italienisch (Italien))", locale: "it_IT" }, { name: "Samantha", locale: "en_US" }]);
  });
});
