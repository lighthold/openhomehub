// Engine choice and fallback (tts.ts AutoTts) with fake engines, and the cloud voices (cloudtts.ts) against mock
// ElevenLabs and Fish Audio servers on 127.0.0.1. Nothing here reaches the real services: the request shapes follow
// their API references (README, Voice), and the real services are untested here.
import { createServer, type IncomingMessage, type Server, type ServerResponse } from "node:http";
import { afterEach, describe, expect, it } from "vitest";
import { CloudError, elevenLabs, fishAudio, KEYCHAIN_SERVICE, readKey, redact } from "../src/cloudtts.ts";
import { defaults } from "../src/config.ts";
import { setupVoices } from "../src/main.ts";
import { AutoTts, type Engine, type OnChunk, type SpeakReq, type StreamEngine, type Synthesizer } from "../src/tts.ts";
import { sleep } from "./fakes.ts";

let closers: { close(): unknown }[] = [];
afterEach(async () => { for (const c of closers) await c.close(); closers = []; });

const bytes = (fill: number, n = 4) => new Uint8Array(n).fill(fill);
// A streaming engine: `pieces` chunks `gapMs` apart after `firstMs`; or it fails before/after its first chunk.
class FakeEngine implements StreamEngine {
  calls: SpeakReq[] = []; up = true; firstMs = 5; gapMs = 5; pieces = 3; fill: number;
  fail: "" | "before" | "after" = ""; closed = false; starts = 0;
  constructor(fill: number) { this.fill = fill; }
  ready() { return this.up; }
  async stream(r: SpeakReq, onChunk: OnChunk, onStart: () => void) {
    this.calls.push(r); onStart(); this.starts++;
    const wait = (ms: number) => new Promise<void>((res, rej) => {
      const t = setTimeout(res, ms);
      r.signal?.addEventListener("abort", () => { clearTimeout(t); rej(r.signal!.reason); }, { once: true });
    });
    await wait(this.firstMs);
    if (this.fail === "before") throw new Error("engine broke, key sk_abcdefghijklmnop1234 in the message");
    for (let i = 0; i < this.pieces; i++) {
      if (i) await wait(this.gapMs);
      onChunk(bytes(this.fill));
      if (this.fail === "after") throw new Error("broke in the middle");
    }
  }
  close() { this.closed = true; }
}
class FakeMac implements Synthesizer { calls: string[] = []; async synth(t: string) { this.calls.push(t); return bytes(9, 6); } }

function setup(engine: Engine = "qwen", opts: { firstChunkMs?: number; cooldownMs?: number } = {}) {
  const logs: Record<string, unknown>[] = [], mac = new FakeMac(), qwen = new FakeEngine(1), cloud = new FakeEngine(2), fish = new FakeEngine(3);
  const settings = () => ({ engine, voices: { de: "Anna", en: "Samantha" }, speakers: { de: "eric", en: "aiden" }, rate: 0 });
  const tts = new AutoTts(settings, e => logs.push(e as Record<string, unknown>), mac, { firstChunkMs: opts.firstChunkMs ?? 200, stallMs: 300, cooldownMs: opts.cooldownMs ?? 60_000 });
  closers.push(tts);
  tts.useEngine("qwen", qwen); tts.useEngine("elevenlabs", cloud); tts.useEngine("fishaudio", fish);
  return { tts, logs, mac, qwen, cloud, fish, settings };
}
const collect = async (s: Synthesizer, text = "Hallo.", lang: "de" | "en" = "de", signal?: AbortSignal) => {
  const chunks: number[] = [];
  const all = await s.synth(text, lang, signal, c => chunks.push(c[0]));
  return { chunks, all: [...all] };
};

describe("engine choice", () => {
  it("speaks with Qwen by default and streams its pieces in order; the result holds all of them", async () => {
    const { tts, qwen, mac } = setup();
    const r = await collect(tts, "Guten Morgen.", "de");
    expect(r.chunks).toEqual([1, 1, 1]);
    expect(r.all).toEqual(Array(12).fill(1));
    expect(qwen.calls.map(c => [c.text, c.lang, c.speaker, c.engine])).toEqual([["Guten Morgen.", "de", "eric", "qwen"]]);
    expect(mac.calls).toEqual([]);
  });
  it("each device speaks with its own engine and speaker", async () => {
    const { tts, qwen, cloud, mac, settings } = setup();
    const kids = tts.forDevice("kids", () => ({ ...settings(), engine: "macos" as const }));
    const office = tts.forDevice("office", () => ({ ...settings(), engine: "elevenlabs" as const, rate: 150 }));
    const kitchen = tts.forDevice("kitchen", () => ({ ...settings(), speakers: { de: "ryan", en: "ryan" } }));
    await Promise.all([kids.synth("Hallo Kinder.", "de"), office.synth("Hi.", "en"), kitchen.synth("Essen.", "de")]);
    expect(mac.calls).toEqual(["Hallo Kinder."]);
    expect(cloud.calls.map(c => [c.key, c.text, c.rate])).toEqual([["office", "Hi.", 150]]);
    expect(qwen.calls.map(c => [c.key, c.speaker])).toEqual([["kitchen", "ryan"]]);
  });
  it("lists the engines a device can switch to: macOS and whatever is set up", () => {
    const logs: object[] = [];
    const tts = new AutoTts(() => ({ voices: { de: "Anna", en: "Samantha" }, rate: 0 }), e => logs.push(e), new FakeMac()); closers.push(tts);
    expect(tts.available()).toEqual(["macos"]);
    tts.useEngine("qwen", new FakeEngine(1));
    expect(tts.available()).toEqual(["macos", "qwen"]);
  });
});

describe("fallback", () => {
  it("Qwen not ready (loading or not installed): the sentence goes to macOS, logged once a minute", async () => {
    const { tts, qwen, mac, logs } = setup();
    qwen.up = false;
    expect((await collect(tts)).chunks).toEqual([9]);
    await collect(tts, "Noch einer.");
    expect(mac.calls).toEqual(["Hallo.", "Noch einer."]);
    expect(logs.filter(l => l.ev === "tts_fallback")).toEqual([{ ev: "tts_fallback", from: "qwen", to: "macos", why: "not ready" }]);
  });
  it("no audio within firstChunkMs: macOS speaks the sentence, and the slow engine's late pieces are dropped", async () => {
    const { tts, qwen, mac, logs } = setup("qwen", { firstChunkMs: 60 });
    qwen.firstMs = 150;
    const t0 = Date.now(), r = await collect(tts);
    expect(Date.now() - t0).toBeLessThan(140);
    expect(r.chunks).toEqual([9]);
    expect(mac.calls).toEqual(["Hallo."]);
    expect(logs).toContainEqual({ ev: "tts_fallback", from: "qwen", to: "macos", why: "no audio within 60 ms", timeout: true });
    qwen.firstMs = 5;                                                  // Qwen is tried again with the next sentence
    expect((await collect(tts)).chunks).toEqual([1, 1, 1]);
  });
  it("an engine that fails before any audio falls back; one that fails in the middle is cut, never repeated", async () => {
    const { tts, qwen, mac, logs } = setup();
    qwen.fail = "before";
    expect((await collect(tts)).chunks).toEqual([9]);
    qwen.fail = "after";
    expect((await collect(tts)).chunks).toEqual([1]);
    expect(mac.calls).toEqual(["Hallo."]);
    expect(logs.find(l => l.ev === "tts_cut")).toMatchObject({ engine: "qwen", why: "broke in the middle" });
  });
  it("a stream that stalls in the middle ends there", async () => {
    const { tts, qwen, logs } = setup();
    qwen.gapMs = 1000;
    const r = await collect(tts);
    expect(r.chunks).toEqual([1]);
    expect(logs.find(l => l.ev === "tts_cut")).toMatchObject({ engine: "qwen", timeout: true });
  });
  it("cloud -> Qwen -> macOS, per sentence; a failed cloud engine is skipped for the cool-down; keys never reach the log", async () => {
    const { tts, cloud, qwen, mac, logs } = setup("elevenlabs", { cooldownMs: 100 });
    expect((await collect(tts)).chunks).toEqual([2, 2, 2]);
    cloud.fail = "before";
    expect((await collect(tts)).chunks).toEqual([1, 1, 1]);
    qwen.fail = "before";
    expect((await collect(tts)).chunks).toEqual([9]);               // cooling down: straight to Qwen, which fails too
    expect(cloud.calls.length).toBe(2);
    await sleep(120);
    cloud.fail = "";
    expect((await collect(tts)).chunks).toEqual([2, 2, 2]);         // tried again after the cool-down
    expect(mac.calls.length).toBe(1);
    expect(logs).toContainEqual(expect.objectContaining({ ev: "tts_fallback", from: "elevenlabs", to: "qwen" }));
    expect(logs).toContainEqual(expect.objectContaining({ ev: "tts_fallback", from: "qwen", to: "macos" }));
    expect(JSON.stringify(logs)).not.toMatch(/sk_abcdefghijklmnop1234/);
  });
  it("a tap stops the sentence: no fallback, no more pieces", async () => {
    const { tts, qwen, mac, logs } = setup();
    qwen.gapMs = 50;
    const ac = new AbortController(), chunks: number[] = [];
    const p = tts.synth("Hallo.", "de", ac.signal, c => chunks.push(c[0]));
    await sleep(20); ac.abort(new Error("tap"));
    await expect(p).rejects.toThrow("tap");
    await sleep(120);
    expect(chunks).toEqual([1]);
    expect(mac.calls).toEqual([]);
    expect(logs.filter(l => l.ev === "tts_fallback" || l.ev === "tts_cut")).toEqual([]);
  });
});

// ---- cloud voices against mock servers ----
type Seen = { method: string; url: string; headers: IncomingMessage["headers"]; body: Record<string, unknown> };
async function mock(handler: (req: Seen, res: ServerResponse) => void | Promise<void>): Promise<{ url: string; seen: Seen[] }> {
  const seen: Seen[] = [];
  const server: Server = createServer((req, res) => {
    let raw = "";
    req.on("data", d => { raw += d; });
    req.on("end", () => { const s = { method: req.method!, url: req.url!, headers: req.headers, body: JSON.parse(raw || "{}") }; seen.push(s); void handler(s, res); });
  });
  await new Promise<void>(r => server.listen(0, "127.0.0.1", r));
  closers.push({ close: () => new Promise(r => { server.closeAllConnections(); server.close(r); }) });
  return { url: `http://127.0.0.1:${(server.address() as { port: number }).port}`, seen };
}
// Streams PCM in uneven pieces (one splits a sample) with pauses, like a chunked HTTP answer.
const streamPcm = async (res: ServerResponse, pieces: number[][], gapMs = 30) => {
  res.writeHead(200, { "content-type": "audio/pcm" });
  for (const p of pieces) { res.write(Buffer.from(p)); await sleep(gapMs); }
  res.end();
};
const KEY = "fake-key-for-the-tests";             // not a real key
const req = (over: Partial<SpeakReq> = {}): SpeakReq => ({ key: "k", text: "Guten Tag.", lang: "de", engine: "elevenlabs", voice: "Anna", speaker: "eric", rate: 0, ...over });

describe("ElevenLabs", () => {
  it("asks the streaming endpoint for 24 kHz PCM and passes the pieces on as they arrive, whole samples only", async () => {
    const srv = await mock((_q, res) => streamPcm(res, [[1, 0, 2], [0, 3, 0, 4], [0]], 40));
    const c = defaults("/x").tts.elevenlabs;
    const e = elevenLabs({ ...c, baseUrl: srv.url }, () => KEY);
    const got: number[][] = [], at: number[] = [], t0 = Date.now();
    let started = 0;
    await e.stream(req({ rate: 222 }), x => { got.push([...x]); at.push(Date.now() - t0); }, () => { started++; });
    expect(started).toBe(1);
    expect(got).toEqual([[1, 0], [2, 0, 3, 0], [4, 0]]);
    expect(at[0]).toBeLessThan(at[2] - 50);                          // streamed, not buffered
    const s = srv.seen[0];
    expect([s.method, s.url]).toEqual(["POST", `/v1/text-to-speech/${c.voiceId}/stream?output_format=pcm_24000`]);
    expect(s.headers["xi-api-key"]).toBe(KEY);
    expect(s.body).toEqual({ text: "Guten Tag.", model_id: "eleven_flash_v2_5", language_code: "de", voice_settings: { speed: 1.2 } });
  });
  it("leaves language_code out for the multilingual v2 models", async () => {
    const srv = await mock((_q, res) => streamPcm(res, [[0, 0]]));
    await elevenLabs({ ...defaults("/x").tts.elevenlabs, modelId: "eleven_multilingual_v2", baseUrl: srv.url }, () => KEY).stream(req(), () => {}, () => {});
    expect(srv.seen[0].body).toEqual({ text: "Guten Tag.", model_id: "eleven_multilingual_v2" });
  });
  it("errors say what went wrong without the key: auth, quota, rate limit, no network", async () => {
    let status = 401;
    const srv = await mock((q, res) => { res.writeHead(status, { "content-type": "application/json" }); res.end(JSON.stringify({ detail: { message: `invalid key ${q.headers["xi-api-key"]}` } })); });
    const e = elevenLabs({ ...defaults("/x").tts.elevenlabs, baseUrl: srv.url }, () => KEY);
    for (const [s, kind] of [[401, "auth"], [402, "quota"], [429, "rate"], [500, "server"]] as const) {
      status = s;
      const err = await e.stream(req(), () => {}, () => {}).then(() => { throw new Error("no error"); }, x => x as CloudError);
      expect(err).toBeInstanceOf(CloudError);
      expect([err.status, err.kind]).toEqual([s, kind]);
      expect(err.message).not.toContain(KEY);
      expect(err.message).toContain("[redacted]");
    }
    const off = elevenLabs({ ...defaults("/x").tts.elevenlabs, baseUrl: "http://127.0.0.1:9" }, () => KEY);
    expect(await off.stream(req(), () => {}, () => {}).catch(x => (x as CloudError).kind)).toBe("network");
  });
  it("is not ready without a key", () => {
    expect(elevenLabs(defaults("/x").tts.elevenlabs, () => null).ready()).toBe(false);
  });
});

describe("Fish Audio", () => {
  it("asks /v1/tts for 24 kHz PCM with the model header and the voice, and streams the answer", async () => {
    const srv = await mock((_q, res) => streamPcm(res, [[5, 0, 6, 0], [7]], 20).then(() => {}));
    const c = { ...defaults("/x").tts.fishaudio, referenceId: "abcdef0123456789", baseUrl: srv.url };
    const got: number[][] = [];
    await fishAudio(c, () => KEY).stream(req({ engine: "fishaudio", lang: "en", text: "Hello.", rate: 100 }), x => got.push([...x]), () => {});
    expect(got).toEqual([[5, 0, 6, 0]]);                             // a lone last byte is no sample
    const s = srv.seen[0];
    expect([s.method, s.url, s.headers.authorization, s.headers.model]).toEqual(["POST", "/v1/tts", `Bearer ${KEY}`, "s3-pro"]);
    expect(s.body).toEqual({ text: "Hello.", format: "pcm", sample_rate: 24000, latency: "balanced", language: "en", reference_id: "abcdef0123456789", prosody: { speed: 0.54 } });
  });
  it("a text answer instead of audio is an error", async () => {
    const srv = await mock((_q, res) => { res.writeHead(200, { "content-type": "application/json" }); res.end("{}"); });
    await expect(fishAudio({ ...defaults("/x").tts.fishaudio, baseUrl: srv.url }, () => KEY).stream(req(), () => {}, () => {})).rejects.toThrow(/text instead of audio/);
  });
});

describe("cloud voice end to end", () => {
  it("a cloud voice that answers 402 (no credit) falls back to Qwen for the sentence; the log has no key", async () => {
    const srv = await mock((_q, res) => { res.writeHead(402, { "content-type": "application/json" }); res.end(`{"detail":"no credit left for key ${KEY}"}`); });
    const cfg = defaults("/nonexistent-data-dir");
    cfg.tts.engine = "elevenlabs"; cfg.tts.elevenlabs.baseUrl = srv.url;
    const logs: Record<string, unknown>[] = [], mac = new FakeMac();
    const tts = new AutoTts(() => ({ engine: "elevenlabs" as const, voices: cfg.tts.voices, rate: 0 }), e => logs.push(e as Record<string, unknown>), mac); closers.push(tts);
    expect(setupVoices(cfg, tts, 1, e => logs.push(e as Record<string, unknown>), v => v === "elevenlabs" ? KEY : null)).toBeNull();   // no Qwen in that data dir
    expect(tts.available()).toEqual(["macos", "elevenlabs"]);
    tts.useEngine("qwen", new FakeEngine(1));
    expect((await collect(tts)).chunks).toEqual([1, 1, 1]);
    const line = logs.find(l => l.ev === "tts_fallback");
    expect(line).toMatchObject({ from: "elevenlabs", to: "qwen" });
    expect(String(line?.why)).toMatch(/quota \(HTTP 402\)/);
    expect(JSON.stringify(logs)).not.toContain(KEY);
    expect(logs).toContainEqual({ ev: "tts_engine", engine: "qwen", available: false, why: "the Qwen runtime is not installed (run scripts/install.sh)" });
  });
});

describe("API keys", () => {
  it("come from the environment first, then the login keychain (security find-generic-password -s <service> -w)", () => {
    const calls: string[][] = [];
    const run = ((cmd: string, args: string[]) => { calls.push([cmd, ...args]); return { status: 0, stdout: "kc-key-123456\n" }; }) as never;
    expect(readKey("elevenlabs", { ELEVENLABS_API_KEY: " env-key-123 " }, run)).toEqual({ key: "env-key-123", from: "env" });
    expect(calls).toEqual([]);
    expect(readKey("fishaudio", {}, run)).toEqual({ key: "kc-key-123456", from: "keychain" });
    expect(calls).toEqual([["security", "find-generic-password", "-s", KEYCHAIN_SERVICE.fishaudio, "-w"]]);
    const none = (() => ({ status: 44, stdout: "" })) as never;
    expect(readKey("fishaudio", {}, none)).toBeNull();
  });
  it("redact hides keys, auth headers and key-looking strings", () => {
    expect(redact("bad key abc123secret here", ["abc123secret"])).toBe("bad key [redacted] here");
    expect(redact('{"xi-api-key": "whatever"} Authorization: Bearer tok.en-1 api_key=zzz')).toBe('{"xi-api-key": "[redacted]"} Authorization: [redacted] api_key=[redacted]');
    expect(redact("token sk_0123456789abcdefXYZ leaked")).toBe("token [redacted] leaked");
  });
});
