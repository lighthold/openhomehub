// The device session (device.ts) with fakes for Hex, the agent and the voice: protocol, turn taking, cancel,
// errors and timeouts, and the device tools (camera, smart home) end to end through the session.
import { mkdtempSync, readdirSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import type { WebSocket } from "ws";
import { afterEach, describe, expect, it, vi } from "vitest";
import type { TurnHooks } from "../src/brain.ts";
import { defaults, type Config } from "../src/config.ts";
import { DeviceSession, PHRASES, type Deps } from "../src/device.ts";
import { SmartEndpointer } from "../src/smartturn.ts";
import { Firmware } from "../src/firmware.ts";
import { Store } from "../src/store.ts";
import { FakeBrain, FakeStt, FakeTts, FakeTurnModel, FakeWs, sleep } from "./fakes.ts";
import { frames, fwImage, SIG, silence, snapBytes, talk, tone } from "./fixtures.ts";

let dirs: string[] = [], sockets: FakeWs[] = [];
afterEach(() => {
  vi.restoreAllMocks();
  for (const ws of sockets) ws.emit("close");                      // ends any running turn and its timers
  for (const d of dirs) rmSync(d, { recursive: true, force: true });
  dirs = []; sockets = [];
});

function harness(over: (c: Config) => void = () => {}, extra: Partial<Pick<Deps, "endpointer" | "engines" | "rateWorks" | "tts" | "wake" | "fetch">> = {}) {
  const dir = mkdtempSync(join(tmpdir(), "device-test-")); dirs.push(dir);
  const cfg = defaults(dir);
  cfg.deviceTokens = ["device-token-0123456789"];
  cfg.vad = { ...cfg.vad, endSilenceMs: 300, noSpeechSeconds: 1, maxTurnSeconds: 4 };
  cfg.ownerName = "Sam"; cfg.timezone = "UTC";
  over(cfg);
  const store = new Store(join(dir, "state.json")), firmware = new Firmware(join(dir, "fw"));
  const stt = new FakeStt(), brain = new FakeBrain(), tts = new FakeTts(), logs: Record<string, unknown>[] = [];
  const got: { transcript?: string; answer?: string } = {};
  const timings: Record<string, unknown>[] = [];
  const voices = [{ name: "Anna", locale: "de_DE" }, { name: "Petra", locale: "de_DE" }, { name: "Samantha", locale: "en_US" }, { name: "Daniel", locale: "en_GB" }, { name: "Alice", locale: "it_IT" }];
  const dev = new DeviceSession({ cfg, store, firmware, stt, brain, tts, log: e => logs.push(e as Record<string, unknown>), voices: () => voices, ...extra,
                                  debug: { transcript: t => { got.transcript = t; }, answer: t => { got.answer = t; }, timings: t => { timings.push(t); } } });
  const ws = new FakeWs(); sockets.push(ws);
  dev.attach(ws as unknown as WebSocket, "device-token-0123456789");
  const text = (m: object) => dev.onMessage(JSON.stringify(m));
  // Streams audio like the device: 20 ms frames in real time, mic on until the relay says thinking/speaking/idle.
  const speak = async (pcm: Uint8Array, opts: { tail?: number } = {}) => {
    const all = [...frames(silence(100)), ...frames(pcm), ...frames(silence(opts.tail ?? 2000))];
    const before = ws.states().length;
    for (const f of all) {
      if (ws.states().slice(before).some(s => s !== "listening")) break;
      await dev.onMessage(f); await sleep(4);                       // faster than real time; the endpointer counts audio
    }
  };
  const until = async (pred: () => boolean, ms = 3000) => { for (const t0 = Date.now(); !pred(); await sleep(5)) if (Date.now() - t0 > ms) throw new Error("timed out"); };
  return { cfg, dir, store, firmware, stt, brain, tts, logs, got, dev, ws, text, speak, until, timings, logged: () => JSON.stringify(logs) };
}

describe("protocol", () => {
  it("stores what hello says and offers each board only its own newer firmware", async () => {
    const h = harness();
    h.firmware.put("cube", "0.9", fwImage("cube"), SIG);
    await h.text({ t: "hello", fw: "0.8", board: "cube", cam: true, home: true, matter: false });
    expect(h.store.data.device).toEqual({ fw: "0.8", board: "cube", cam: true, matter: false, home: true, touch: false });
    expect(h.ws.json().find(m => m.ota)?.ota).toMatchObject({ version: "0.9", size: 70_000, board: "cube" });
    h.ws.sent.length = 0;
    await h.text({ t: "hello", fw: "0.6" });                          // an old orb: no board, nothing stored for it
    expect(h.store.data.device.board).toBe("orb");
    expect(h.ws.json().filter(m => m.ota)).toEqual([]);
    await h.text({ t: "hello", fw: "0.9", board: "cube" });           // up to date
    expect(h.ws.json().filter(m => m.ota)).toEqual([]);
  });

  it("offers a stable release over its preview but waits for a valid current version", async () => {
    const h = harness();
    h.firmware.put("cube", "0.10", fwImage("cube"), SIG);
    for (const fw of [undefined, "0.9-dev.unknown", "0.9".padEnd(60, "0")]) {
      await h.text({ t: "hello", fw, board: "cube" });
      expect(h.ws.json().filter(m => m.ota)).toEqual([]);
      expect(h.store.data.device.fw).toBeUndefined();
    }
    await h.text({ t: "hello", fw: "0.10.0-dev.a12bc34", board: "cube" });
    expect(h.store.data.device.fw).toBe("0.10.0-dev.a12bc34");
    expect(h.ws.json().find(m => m.ota)?.ota.version).toBe("0.10");
  });

  it("only switches advertised aliases and waits for the accessory response", async () => {
    const h = harness();
    await h.text({ t: "hello", proto: 6, switches: ["desk", "light-1"] });
    expect((await h.dev.callTool("list_matter_switches", {})).text).toBe("desk, light-1");
    for (const args of [{ name: "other", on: true }, { name: "desk", on: 1 }, { name: "desk", on: true, node: 1 }])
      await h.dev.callTool("set_matter_switch", args);
    expect(h.ws.json().some(m => m.matter_switch)).toBe(false);
    for (const result of ["ok", "failed", "invalid"]) {
      const pending = h.dev.callTool("set_matter_switch", { name: "desk", on: false });
      const { id, ...body } = h.ws.json().at(-1)!.matter_switch;
      expect(body).toEqual({ name: "desk", on: false });
      await h.text({ t: "control_result", id, result });
      expect((await pending).text).toContain(result === "ok" ? "accepted" : result === "failed" ? "did not confirm" : "rejected");
    }
    await h.text({ t: "switches", list: ["hall"] });
    expect(h.dev.matterSwitches()).toEqual(["hall"]);
    expect((await h.dev.control({ kind: "matter_switch", name: "desk", on: true })).result).toBe("invalid");
  });

  it("waits for CASE setup and never resends an unconfirmed Matter request", async () => {
    const h = harness();
    await h.text({ t: "hello", proto: 6, switches: ["desk"] });
    expect(h.dev.tools().map(t => t.name)).toContain("set_matter_switch");
    vi.useFakeTimers();
    try {
      const first = h.dev.callTool("set_matter_switch", { name: "desk", on: true });
      const id = h.ws.json().at(-1)!.matter_switch.id;
      await vi.advanceTimersByTimeAsync(8000);
      await h.text({ t: "control_result", id, result: "ok" });
      expect((await first).text).toContain("accepted");
      const next = h.dev.callTool("set_matter_switch", { name: "desk", on: false });
      await h.text({ t: "control_result", id, result: "ok" });
      await vi.advanceTimersByTimeAsync(12000);
      expect((await next).text).toContain("did not confirm");
      expect(h.ws.json().filter(m => m.matter_switch)).toHaveLength(2);
      await h.text({ t: "hello", proto: 6 });
      expect(h.dev.tools().map(t => t.name)).not.toContain("set_matter_switch");
    } finally { vi.useRealTimers(); }
  });

  it("revokes malformed and stale Matter lists and never falls back to legacy switching", async () => {
    const h = harness();
    for (const list of [[], ["bad alias"], ["a", "a"], [1], ["a".repeat(33)], Array.from("123456789"), null]) {
      await h.text({ t: "hello", proto: 6, switches: ["lamp"] });
      await h.text({ t: "switches", list });
      expect(h.dev.info().switches).toBe(false);
    }
    await h.text({ t: "hello", proto: 5, switches: ["lamp"] });
    await h.text({ t: "switches", list: ["lamp"] });
    expect((await h.dev.control({ kind: "matter_switch", name: "lamp", on: true })).result).toBe("invalid");
    expect(h.ws.json().some(m => m.matter_switch)).toBe(false);
    await h.text({ t: "hello", proto: 6, switches: ["lamp"] });
    const pending = h.dev.callTool("set_matter_switch", { name: "lamp", on: true });
    h.ws.emit("close");
    expect((await pending).text).toContain("did not confirm");
    expect(h.dev.matterSwitches()).toEqual([]);
  });

  it("matches out-of-order results and reports the applied volume even at the limit", async () => {
    const h = harness();
    await h.text({ t: "hello", proto: 6 });
    const timer = h.dev.callTool("set_timer", { seconds: 1 });
    const volume = h.dev.callTool("set_volume", { change: "up" });
    const id = h.ws.json().find(m => m.timer)!.timer.id;
    const other = h.ws.json().find(m => m.volume)!.volume.id;
    expect(id).toBeGreaterThan(0);
    expect(other).not.toBe(id);
    for (const level of [0, 11, 1.5, "6", undefined])
      await h.text({ t: "control_result", id: other, result: "ok", level });
    await h.text({ t: "control_result", id: other, result: "ok", level: 10 });
    expect((await volume).text).toBe("Volume is now 10 of 10.");
    expect(h.dev.timerEnds()).toBe(0);
    await h.text({ t: "control_result", id: String(id), result: "invalid" });
    await h.text({ t: "control_result", id, result: "full" });
    await h.text({ t: "timer", left: 1 });
    await h.text({ t: "control_result", id, result: "ok" });
    expect((await timer).text).toBe("Timer started for 1 second.");
    expect(h.dev.timerEnds()).toBeGreaterThan(Date.now());
  });

  it("distinguishes a full alarm list, a failed save and an invalid command", async () => {
    const h = harness();
    await h.text({ t: "hello", proto: 6 });
    for (const [result, message] of [["full", "slots are full"], ["failed", "unchanged"], ["invalid", "rejected"], ["ok", "Alarm set"]]) {
      const setting = h.dev.callTool("set_alarm", { time: "8:15", label: "a\nb" + "ü".repeat(20) });
      const alarm = h.ws.json().at(-1)!.alarm;
      expect(alarm.label).toBe("a b" + "ü".repeat(18));
      await h.text({ t: "control_result", id: alarm.id, result });
      expect((await setting).text).toContain(message);
    }
    const cancelling = h.dev.callTool("cancel_alarm", { time: "8:15" });
    const alarm = h.ws.json().at(-1)!.alarm;
    expect(alarm.time).toBe("08:15");
    await h.text({ t: "control_result", id: alarm.id, result: "ok" });
    expect((await cancelling).text).toBe("Alarm at 08:15 cancelled.");
  });

  it("never turns malformed arguments into a cancel-all or a change to the volume", async () => {
    const h = harness();
    await h.dev.callTool("cancel_alarm", {});
    await h.dev.callTool("cancel_alarm", { time: "24:00" });
    await h.dev.callTool("set_timer", { minutes: NaN, seconds: 3 });
    await h.dev.callTool("set_volume", { change: "higher" });
    await h.dev.callTool("set_volume", { change: "set", level: 4.5 });
    expect(h.ws.json()).toEqual([]);
  });

  it("does not retry or apply a late reply to the next command", async () => {
    const h = harness();
    await h.text({ t: "hello", proto: 6 });
    vi.useFakeTimers();
    try {
      const first = h.dev.callTool("cancel_timer", {});
      const id = h.ws.json().at(-1)!.timer.id;
      await vi.advanceTimersByTimeAsync(3000);
      expect((await first).text).toContain("did not confirm");
      const second = h.dev.callTool("cancel_timer", {});
      await h.text({ t: "control_result", id, result: "ok" });
      await h.text({ t: "control_result", id: h.ws.json().at(-1)!.timer.id, result: "invalid" });
      expect((await second).text).toContain("rejected");
      expect(h.ws.json().filter(m => m.timer)).toHaveLength(2);
    } finally { vi.useRealTimers(); }
  });

  it("drops pending requests and ignores the replaced socket, including its hello", async () => {
    const h = harness(), next = new FakeWs();
    await h.text({ t: "hello", proto: 6 });
    const pending = h.dev.callTool("cancel_timer", {});
    h.ws.readyState = 2;
    sockets.push(next);
    h.dev.attach(next as unknown as WebSocket);
    expect((await pending).text).toContain("did not confirm");
    h.ws.emit("message", Buffer.from('{"t":"hello","proto":6}'), false);
    await h.text({ t: "hello", proto: 5 });
    expect((await h.dev.callTool("set_timer", { seconds: 30 })).text).toContain("cannot confirm");
    expect(next.json().filter(m => m.timer)).toEqual([{ timer: { op: "set", secs: 30 } }]);
    expect(h.dev.timerEnds()).toBe(0);
    await h.text({ t: "hello", proto: 6 });
    const change = h.dev.callTool("cancel_timer", {});
    const id = next.json().at(-1)!.timer.id;
    h.ws.emit("message", Buffer.from(JSON.stringify({ t: "control_result", id, result: "ok" })), false);
    next.emit("close");
    expect((await change).text).toContain("did not confirm");
  });

  it("keeps the device's alarms and timer for the tools", async () => {
    const h = harness();
    await h.text({ t: "alarms", list: [{ time: "06:30", label: "work" }] });
    await h.text({ t: "timer", left: 90 });
    expect((await h.dev.callTool("list_alarms", {})).text).toBe("Alarms: 06:30 work.");
    expect((await h.dev.callTool("check_timer", {})).text).toMatch(/^1 minute 30 seconds|^1 minute 29 seconds/);
    await h.dev.callTool("set_volume", { change: "set", level: 3 });
    expect(h.ws.json()).toContainEqual({ volume: { op: "set", level: 3 } });
    await h.dev.callTool("set_alarm", { time: "7:05", label: "gym" });
    expect(h.ws.json()).toContainEqual({ alarm: { op: "set", time: "07:05", label: "gym" } });
    expect((await h.dev.callTool("set_alarm", { time: "25:00" })).text).toMatch(/Invalid time/);
    await h.dev.callTool("set_timer", { minutes: 12 });
    expect(h.ws.json()).toContainEqual({ timer: { op: "set", secs: 720 } });
    expect((await h.dev.callTool("get_time", {})).text).toMatch(/\d{2}:\d{2}/);
  });

  it("keeps only valid alarms from the device: HH:MM and a label of at most 60 characters", async () => {
    const h = harness();
    await h.text({ t: "alarms", list: [{ time: "06:30", label: "work" }, { time: "24:00" }, { time: "7:05" }, { time: "23:59", label: "x".repeat(200) },
                                       "06:30", null, { time: "12:60" }, { time: "00:00", label: 5 }, { label: "no time" }, { time: "08:15", label: "" }] });
    expect(h.store.data.alarms).toEqual([{ time: "06:30", label: "work" }, { time: "23:59", label: "x".repeat(60) }, { time: "08:15" }]);
    expect(h.logs).toContainEqual({ ev: "alarms_dropped", count: 7 });
    expect(h.logged()).not.toMatch(/no time/);
  });

  it("a second connection while the first one answers pings is refused with a clear reason; the first one stays", async () => {
    const h2 = harness(), first = h2.ws;
    const second = new FakeWs(); sockets.push(second);
    h2.dev.attach(second as unknown as WebSocket, "device-token-0123456789");
    await h2.until(() => second.closed !== null);
    expect(second.closed).toEqual([4409, "token already connected"]);
    expect(second.json()).toEqual([{ busy: { reason: "token_in_use", retry: 30 } }]);
    expect(first.closed).toBeNull();
    expect(h2.logs).toContainEqual({ ev: "device_refused", why: "token_in_use" });
    first.sent.length = 0;
    h2.dev.send({ ping: 1 });
    expect(first.json()).toEqual([{ ping: 1 }]);                     // the session still talks to the first one
    const other = new FakeWs(); sockets.push(other);
    h2.dev.attach(other as unknown as WebSocket, "second-device-token-xyz");
    await h2.until(() => other.closed !== null);
    expect(other.closed).toEqual([4409, "another device is connected"]);
    expect(other.json()).toEqual([{ busy: { reason: "other_device", retry: 30 } }]);
  });

  it("a connection that no longer answers pings (a device that rebooted) is replaced, and the newcomer's hello is kept", async () => {
    const h = harness();
    h.dev.aliveTimeoutMs = 100;
    h.ws.pongs = false;
    const second = new FakeWs(); sockets.push(second);
    h.dev.attach(second as unknown as WebSocket, "device-token-0123456789");
    second.emit("message", Buffer.from(JSON.stringify({ t: "hello", fw: "0.9", board: "cube" })), false);   // sent while held
    expect(h.ws.closed).toBeNull();
    await h.until(() => h.ws.closed !== null);
    expect(h.ws.closed).toEqual([1000, "replaced"]);
    expect(second.closed).toBeNull();
    await h.until(() => h.store.data.device.board === "cube");
    expect(second.json().some(m => m.look)).toBe(true);              // the hello was answered on the new connection
    const third = new FakeWs(); sockets.push(third);
    second.readyState = 3;                                           // closed without a close event yet: no ping needed
    h.dev.attach(third as unknown as WebSocket, "device-token-0123456789");
    expect(h.dev.online()).toBe(true);
    expect(third.closed).toBeNull();
  });
});

// Firmware with protocol 3: a wake word's turn starts with the 1.5 s before the detection (preroll.ts, verify.ts).
describe("pre-roll and the wake-word check", () => {
  const kira = { report() {}, bot: (a: string) => a === "kira" ? { agent: "kira", wake: "Kira", phrase: "Kira" } : null };
  // 1.5 s: quiet, the name (900 ms of "speech"), quiet until the detection 400 ms later (rise 300 ms before it).
  const PRE = [silence(200), talk(900), silence(400)];
  const preRoll = () => { const out = new Uint8Array(PRE.reduce((n, p) => n + p.length, 0)); let o = 0; for (const p of PRE) { out.set(p, o); o += p.length; } return out; };
  const wake = { t: "wake", bot: "kira", pre: preRoll().length, det: 0, rise: 300 };

  it("transcribes the command from where the name ended, after the check heard the name", async () => {
    const h = harness(() => {}, { wake: kira });
    h.stt.next = ["Kira", "Wie spät ist es?"];
    await h.text(wake);
    for (const f of frames(preRoll())) await h.dev.onMessage(f);
    await h.speak(talk(800));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.stt.calls).toBe(2);
    expect(h.got.transcript).toBe("Wie spät ist es?");
    expect(h.brain.inputs[0].bot).toBe("kira");
    // The command's audio: the pre-roll after the cut (300 + 60 ms before the detection) and what came after.
    const log = h.logs.find(l => l.ev === "preroll")!;
    expect(log).toMatchObject({ ms: Math.round(preRoll().length / 32), cut_ms: 360, rise: true });
    expect(h.logs.find(l => l.ev === "wake_verify")).toMatchObject({ ok: true, why: "heard" });
    expect(h.logged()).not.toContain("Kira\"");                     // what was heard is never logged
  });

  it("a refusal sends the device back to idle without a word, and the command is never transcribed", async () => {
    const h = harness(() => {}, { wake: kira });
    h.stt.next = ["Wie war das Wetter?"];
    await h.text(wake);
    for (const f of frames(preRoll())) await h.dev.onMessage(f);
    await h.speak(talk(800));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.stt.calls).toBe(1);
    expect(h.brain.inputs).toEqual([]);
    expect(h.ws.audioBytes()).toBe(0);
    expect(h.logs.find(l => l.ev === "turn")).toMatchObject({ result: "not_wake" });
  });

  it("fails open when speech to text is down, and is off with wakeVerify.enabled false", async () => {
    for (const off of [false, true]) {
      const h = harness(c => { c.wakeVerify.enabled = !off; }, { wake: kira });
      h.stt.next = ["nichts"];
      if (!off) h.stt.fail = true;
      await h.text(wake);
      for (const f of frames(preRoll())) await h.dev.onMessage(f);
      if (!off) setTimeout(() => { h.stt.fail = false; }, 50);
      await h.speak(talk(800));
      await h.until(() => h.ws.states().includes("idle"));
      expect(h.brain.inputs).toHaveLength(1);
      expect(h.logs.some(l => l.ev === "wake_verify")).toBe(!off);
    }
  });

  it("a tap-started turn and older firmware's wake have no pre-roll and no check", async () => {
    const h = harness(() => {}, { wake: kira });
    await h.speak(talk(800));                                      // a tap: just the mic stream
    await h.until(() => h.ws.states().includes("idle"));
    await sleep(450);                                              // the device's mic pauses between turns
    await h.text({ t: "wake", bot: "kira" });                      // firmware 0.9: no pre-roll
    await h.speak(talk(800));
    await h.until(() => h.ws.states().filter(s => s === "idle").length === 2);
    expect(h.stt.calls).toBe(2);
    expect(h.brain.inputs.map(i => i.bot)).toEqual([undefined, "kira"]);
    expect(h.logs.some(l => l.ev === "preroll" || l.ev === "wake_verify")).toBe(false);
  });

  it("a pre-roll without a bot (the default model) still cuts the command, without a check", async () => {
    const h = harness();
    await h.text({ ...wake, bot: "" });
    for (const f of frames(preRoll(), 1000)) await h.dev.onMessage(f);   // frames that straddle the cut
    await h.speak(talk(800));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.stt.calls).toBe(1);
    expect(h.logs.find(l => l.ev === "preroll")).toMatchObject({ cut_ms: 360 });
  });
});

describe("voice turns", () => {
  it("with Silero and Smart Turn (fakes, a few ms each): ends when Smart Turn says complete, and logs how", async () => {
    const model = new FakeTurnModel(); model.delayMs = 1;
    let cfgRef!: Config;
    const h = harness(c => { cfgRef = c; }, { endpointer: cb => new SmartEndpointer(cfgRef.vad, model, cb) });
    await h.speak(talk(1000));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.ws.states()).toEqual(["listening", "thinking", "speaking", "idle"]);
    expect(h.stt.calls).toBe(1);
    expect(model.turnAudio).toHaveLength(1);
    expect(h.logs).toContainEqual(expect.objectContaining({ ev: "end_of_speech", engine: "smart", by: "smart_turn" }));
    const eos = h.logs.find(l => l.ev === "end_of_speech")!;
    expect(eos.pause_ms).toBeGreaterThanOrEqual(200);
  });
  it("the energy detector logs how it ended too", async () => {
    const h = harness();
    await h.speak(tone(800));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.logs).toContainEqual({ ev: "end_of_speech", engine: "energy", by: "silence" });
  });
  it("listens, thinks, speaks each sentence and goes idle after the last audio", async () => {
    const h = harness();
    await h.speak(tone(800));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.ws.states()).toEqual(["listening", "thinking", "speaking", "idle"]);
    expect(h.stt.calls).toBe(1);
    expect(h.stt.lastWavBytes).toBeGreaterThan(44 + 800 * 32);       // the whole utterance went to Hex as a WAV
    expect(h.brain.inputs[0].text).toBe("Wie spät ist es?");
    expect(h.brain.inputs[0].persona).toContain("small orb");
    expect(h.tts.calls).toEqual([{ text: "Es ist halb acht.", lang: "de" }, { text: "Schönen Abend noch!", lang: "de" }]);
    expect(h.ws.audioBytes()).toBe(2 * 9600);
    expect(Math.max(...h.ws.sent.filter((m): m is Uint8Array => m instanceof Uint8Array).map(b => b.length))).toBeLessThanOrEqual(2048);
    expect(h.got).toEqual({ transcript: "Wie spät ist es?", answer: "Es ist halb acht. Schönen Abend noch!" });
  });

  it("speaks English answers with the English voice", async () => {
    const h = harness();
    h.stt.text = "What time is it?";
    h.brain.script = async (_i, hk) => { hk.onText("It's half past seven."); return { stopReason: "end_turn" }; };
    await h.speak(tone(600));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.tts.calls).toEqual([{ text: "It's half past seven.", lang: "en" }]);
  });

  it("goes idle without Hex when nobody speaks, and ignores that turn's late mic frames", async () => {
    const h = harness();
    await h.speak(silence(10), { tail: 1500 });
    expect(h.ws.states()).toEqual(["idle"]);
    expect(h.stt.calls).toBe(0);
    await h.dev.onMessage(silence(20));                              // still the same stream: dropped
    expect(h.dev.inTurn()).toBe(false);
    await sleep(450);                                                // a gap: a new wake
    await h.dev.onMessage(silence(20));
    expect(h.dev.inTurn()).toBe(true);
  });

  it("ends the turn at maxTurnSeconds while someone keeps talking", async () => {
    const h = harness(c => { c.vad.maxTurnSeconds = 1; });
    await h.speak(tone(3000));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.ws.states().slice(0, 2)).toEqual(["listening", "thinking"]);
    expect(h.stt.lastWavBytes).toBeLessThan(44 + 1100 * 32);
  });

  it("goes idle quietly when Hex hears nothing", async () => {
    const h = harness();
    h.stt.text = "";
    await h.speak(tone(500));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.brain.inputs).toEqual([]);
    expect(h.tts.calls).toEqual([]);
  });

  it("a tap during the answer stops the agent, the speech and the turn", async () => {
    const h = harness();
    h.brain.script = (_i, hk, sig) => new Promise((_, rej) => { hk.onText("Erster Satz ist hier. "); sig.addEventListener("abort", () => rej(sig.reason)); });
    await h.speak(tone(500));
    await h.until(() => h.ws.states().includes("speaking"));
    await h.text({ t: "cancel" });
    expect(h.brain.aborted).toBe(1);
    expect(h.ws.states().at(-1)).toBe("idle");
    expect(h.dev.inTurn()).toBe(false);
    expect(h.dev.queuedMs()).toBe(0);
    await sleep(50);
    expect(h.ws.states().filter(s => s === "idle").length).toBe(1);   // no second idle from the cancelled turn
  });

  // The firmware drops states, {"listen"} and speech from its cancel until {"cancelled":seq} arrives, so whatever
  // the relay sends after that answer must belong to what comes next, and nothing of the cancelled turn may follow it.
  it("a cancel with a sequence number is answered with {cancelled}, never with an idle, and nothing of the turn follows", async () => {
    const h = harness();
    h.brain.script = (_i, hk, sig) => new Promise((_, rej) => { hk.onText("Erster Satz ist hier. Zweiter Satz kommt gleich. "); sig.addEventListener("abort", () => rej(sig.reason)); });
    await h.speak(tone(500));
    await h.until(() => h.ws.states().includes("speaking"));
    await h.text({ t: "cancel", seq: 7 });
    const ack = h.ws.sent.findIndex(m => !(m instanceof Uint8Array) && (m as { cancelled?: number }).cancelled !== undefined);
    expect(h.ws.sent[ack]).toEqual({ cancelled: 7 });
    expect(h.brain.aborted).toBe(1);
    expect(h.dev.inTurn()).toBe(false);
    await sleep(300);                                                // the pacer's ticks and the aborted voice would show here
    expect(h.ws.sent.slice(ack + 1)).toEqual([]);
    expect(h.ws.states()).not.toContain("idle");                      // the device went idle itself; an idle now would end its next turn
  });

  it("the wake word over a reply: the new turn's messages all come after the answer to the cancel, and it is answered", async () => {
    const h = harness();
    h.stt.next = ["Erzähl mir etwas Langes.", "Wie spät ist es?"];
    let call = 0;
    h.brain.script = (_i, hk, sig) => {
      if (call++ === 0) return new Promise((_, rej) => { hk.onText("Es war einmal ein langer Satz. "); sig.addEventListener("abort", () => rej(sig.reason)); });
      hk.onText("Es ist zwölf Uhr."); return Promise.resolve({ stopReason: "end_turn" });
    };
    await h.speak(tone(500));
    await h.until(() => h.ws.states().includes("speaking"));
    // What firmware/openhomehub/openhomehub.ino does on the wake word while it speaks: cancel, then the new mic stream.
    await h.text({ t: "cancel", seq: 1 });
    const ack = h.ws.sent.length - 1;
    expect(h.ws.sent[ack]).toEqual({ cancelled: 1 });
    await h.speak(tone(500));
    await h.until(() => h.ws.states().filter(s => s === "idle").length === 1, 5000);
    const after = h.ws.sent.slice(ack + 1).filter((m): m is Record<string, unknown> => !(m instanceof Uint8Array) && "state" in m).map(m => m.state);
    expect(after).toEqual(["listening", "thinking", "speaking", "idle"]);   // the device acts on these; none is the old turn's
    expect(h.got.transcript).toBe("Wie spät ist es?");
    expect(h.got.answer).toBe("Es ist zwölf Uhr.");
  });

  it("a cancel with nothing running is answered all the same; one without seq keeps the old answer", async () => {
    const h = harness();
    await h.text({ t: "cancel", seq: 3 });
    expect(h.ws.json()).toEqual([{ cancelled: 3 }]);
    await h.text({ t: "cancel" });                                    // firmware before the sequence numbers: nothing ran, no answer
    await h.text({ t: "cancel", seq: -1 });                           // not a sequence number: treated like none
    expect(h.ws.json()).toEqual([{ cancelled: 3 }]);
    await h.text({ t: "hello", fw: "0.9", board: "orb-mini" });
    expect(h.ws.json()[1]).toEqual({ proto: 6 });                     // the first answer to hello
  });

  it("asks Home Assistant itself when config.json has it: nothing goes to the device, the token stays on the Mac", async () => {
    const calls: { url: string; auth: string; body: string }[] = [];
    const fake = (async (url: string, init: RequestInit) => {
      calls.push({ url, auth: String((init.headers as Record<string, string>).authorization), body: String(init.body) });
      return new Response(JSON.stringify({ response: { response_type: "action_done", speech: { plain: { speech: "Licht ist aus" } } } }), { status: 200 });
    }) as unknown as typeof fetch;
    const h = harness(c => { c.homeAssistant = { url: "http://192.0.2.10:8123/", token: "example-home-assistant-token-0123456789" }; }, { fetch: fake });
    await h.text({ t: "hello", fw: "0.9", board: "orb", proto: 5, home: false });
    expect(h.dev.info().home).toBe(true);                                 // the agent gets home_control
    expect(await h.dev.requestHome("Licht aus", "de")).toEqual({ ok: true, type: "action_done", speech: "Licht ist aus" });
    expect(calls).toEqual([{ url: "http://192.0.2.10:8123/api/conversation/process", auth: "Bearer example-home-assistant-token-0123456789",
                             body: JSON.stringify({ text: "Licht aus", language: "de" }) }]);
    expect(h.ws.json().some(m => "home" in m || "ha" in m)).toBe(false);
    expect(h.logged()).not.toContain("example-home-assistant-token");
    const own = harness();                                                // not set: the device asks, as before
    await own.text({ t: "hello", fw: "0.9", board: "orb", home: true });
    void own.dev.requestHome("Licht aus", "de");
    expect(own.ws.json().filter(m => "home" in m)).toHaveLength(1);
  });

  it("a tap while still listening drops the turn before Hex", async () => {
    const h = harness();
    for (const f of frames(new Uint8Array([...silence(100), ...tone(300)]))) await h.dev.onMessage(f);
    await h.text({ t: "cancel" });
    expect(h.ws.states()).toEqual(["listening", "idle"]);
    expect(h.dev.inTurn()).toBe(false);
    expect(h.stt.calls).toBe(0);
  });

  it("says it could not hear when Hex fails", async () => {
    const h = harness();
    h.stt.fail = true;
    await h.speak(tone(500));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.tts.calls).toEqual([{ text: PHRASES.de.notHeard, lang: "de" }]);
    expect(h.logs).toContainEqual(expect.objectContaining({ ev: "stt_failed" }));
  });

  it("says the brain is unreachable when the agent fails, and too slow when it times out", async () => {
    const h = harness(c => { c.agent.turnTimeoutSeconds = 0.2; c.defaultLanguage = "en"; });
    h.stt.text = "What's new?";
    h.brain.script = async () => { throw new Error("agent exited with code 1"); };
    await h.speak(tone(500));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.tts.calls.at(-1)).toEqual({ text: PHRASES.en.brainDown, lang: "en" });
    h.brain.script = (_i, _h, sig) => new Promise((_, rej) => sig.addEventListener("abort", () => rej(sig.reason)));
    h.ws.sent.length = 0;
    await sleep(450);
    await h.speak(tone(500));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.tts.calls.at(-1)).toEqual({ text: PHRASES.en.tooSlow, lang: "en" });
    expect(h.logs).toContainEqual(expect.objectContaining({ ev: "agent_failed", timeout: true }));
  });

  it("says it can't do that when the agent's request was denied and it said nothing", async () => {
    const h = harness();
    h.brain.script = async (_i, hk) => { hk.onDenied("rm -rf"); return { stopReason: "end_turn" }; };
    await h.speak(tone(500));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.tts.calls).toEqual([{ text: PHRASES.de.cantDo, lang: "de" }]);
  });

  it("strips markdown and URLs before speaking", async () => {
    const h = harness();
    h.brain.script = async (_i, hk) => { hk.onText("**Klar!** Schau auf https://example.com nach, dort steht es."); return { stopReason: "end_turn" }; };
    await h.speak(tone(500));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.tts.calls.map(c => c.text)).toEqual(["Klar! Schau auf nach, dort steht es."]);
  });

  it("a speech failure still ends the turn", async () => {
    const h = harness();
    h.tts.fail = true;
    await h.speak(tone(500));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.logs).toContainEqual(expect.objectContaining({ ev: "tts_failed" }));
  });

  it("the alarm greeting is a turn the relay starts itself, in the default language", async () => {
    const h = harness();
    await h.text({ t: "greet", reason: "alarm", label: "work" });
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.ws.states()).toEqual(["thinking", "speaking", "idle"]);
    expect(h.brain.inputs[0].text).toMatch(/Sam's alarm just went off.*"work"/);
    expect(h.stt.calls).toBe(0);
  });

  it("closing the device's connection ends a running turn", async () => {
    const h = harness();
    h.brain.script = (_i, _h, sig) => new Promise((_, rej) => sig.addEventListener("abort", () => rej(sig.reason)));
    await h.speak(tone(500));
    await h.until(() => h.brain.inputs.length === 1);
    h.ws.emit("close");
    expect(h.brain.aborted).toBe(1);
    expect(h.dev.online()).toBe(false);
  });

  it("logs timings and codes but never what was said or answered", async () => {
    const h = harness();
    h.stt.text = "Wo ist mein Schlüsselbund?";
    h.brain.script = async (_i, hk) => { hk.onText("Er liegt auf dem Küchentisch."); return { stopReason: "end_turn" }; };
    await h.speak(tone(500));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.logs).toContainEqual(expect.objectContaining({ ev: "timings", kind: "voice", stt_ms: expect.any(Number), first_audio_ms: expect.any(Number) }));
    expect(h.logged()).not.toMatch(/Schlüssel|Küchentisch/);
    expect(JSON.stringify(h.store.data)).not.toMatch(/Schlüssel|Küchentisch/);
  });
});

describe("look (camera)", () => {
  it("is offered only when hello says cam:true", async () => {
    const h = harness();
    const names = () => h.dev.tools().map(t => t.name);
    await h.text({ t: "hello", board: "cube", cam: false });
    expect(names()).not.toContain("look");
    expect((await h.dev.callTool("look", {})).text).toBe("Unknown tool.");
    await h.text({ t: "hello", board: "cube", cam: true, matter: true, home: true });
    expect(names()).toEqual(expect.arrayContaining(["look", "show_matter_code", "home_control"]));
  });

  it("asks the device for one picture and hands the JPEG to the agent, keeping and logging nothing", async () => {
    const h = harness();
    await h.text({ t: "hello", fw: "0.9", board: "cube", cam: true });
    await h.dev.onMessage(tone(100));                               // in a turn
    const out = h.dev.callTool("look", { question: "mug?" });
    await h.until(() => h.ws.json().some(m => m.snap));
    const id = h.ws.json().find(m => m.snap)!.snap.id;
    await h.dev.onMessage(snapBytes(id));
    const r = await out;
    expect(r.image?.mimeType).toBe("image/jpeg");
    expect([...r.image!.data.subarray(0, 2)]).toEqual([0xff, 0xd8]);
    expect(h.logs).toContainEqual(expect.objectContaining({ ev: "look", bytes: 14 }));
    expect(JSON.stringify(h.store.data)).not.toMatch(/snap|jpeg|image/i);
  });

  it("works only while someone is talking to the device", async () => {
    const h = harness();
    await h.text({ t: "hello", board: "cube", cam: true });
    expect((await h.dev.callTool("look", {})).text).toMatch(/only be used while someone is talking/);
    expect(h.ws.json().filter(m => m.snap)).toEqual([]);
  });

  it("reports a missing camera, ignores other requests' errors, and times out", async () => {
    const h = harness();
    await h.text({ t: "hello", board: "cube", cam: true });
    await h.dev.onMessage(tone(100));
    const out = h.dev.callTool("look", {});
    await h.until(() => h.ws.json().some(m => m.snap));
    const id = h.ws.json().find(m => m.snap)!.snap.id;
    await h.text({ t: "snap_error", id: id + 1, err: "capture failed" });   // another request's error: ignored
    await h.text({ t: "snap_error", id, err: "no camera" });
    expect((await out).text).toMatch(/camera isn't connected/);
    h.dev.snapTimeoutMs = 50;
    expect((await h.dev.callTool("look", {})).text).toMatch(/did not answer in time/);
  });

  it("drops a picture nobody asked for: no turn, nothing kept", async () => {
    const h = harness();
    await h.dev.onMessage(snapBytes(1234));
    expect(h.dev.inTurn()).toBe(false);
    expect(h.logs).toContainEqual({ ev: "snap_unexpected", bytes: 14 });
  });

  it("a tap releases a waiting picture request", async () => {
    const h = harness();
    await h.text({ t: "hello", board: "cube", cam: true });
    await h.dev.onMessage(tone(100));
    const out = h.dev.callTool("look", {});
    await h.until(() => h.ws.json().some(m => m.snap));
    await h.text({ t: "cancel" });
    expect((await out).text).toMatch(/failed/);
  });
});

describe("home_control (Home Assistant through the device)", () => {
  const ask = async (h: ReturnType<typeof harness>, text: string) => {
    const before = h.ws.json().filter(m => m.home).length;
    const out = h.dev.callTool("home_control", { text, language: "en" });
    await h.until(() => h.ws.json().filter(m => m.home).length > before);
    return { out, req: h.ws.json().filter(m => m.home).at(-1)!.home };
  };

  it("passes the sentence to the device and its answer back, logging only codes", async () => {
    const h = harness();
    await h.text({ t: "hello", board: "orb", home: true });
    const fetch = vi.spyOn(globalThis, "fetch");
    const { out, req } = await ask(h, "turn off the desk lamp");
    expect(req).toMatchObject({ text: "turn off the desk lamp", lang: "en" });
    await h.text({ t: "home", id: req.id, ok: true, type: "action_done", speech: "Turned off the desk lamp" });
    expect((await out).text).toContain('"Turned off the desk lamp"');
    expect(fetch).not.toHaveBeenCalled();                            // Home Assistant is the device's job, not the relay's
    expect(h.logs).toContainEqual(expect.objectContaining({ ev: "home", ok: true, type: "action_done" }));
    expect(h.logged()).not.toContain("desk lamp");
  });

  it("keeps parallel requests apart", async () => {
    const h = harness();
    await h.text({ t: "hello", board: "orb", home: true });
    const a = await ask(h, "kitchen off"), b = await ask(h, "hall off");
    expect(a.req.id).not.toBe(b.req.id);
    await h.text({ t: "home", id: b.req.id, ok: true, speech: "Hall off" });
    await h.text({ t: "home", id: a.req.id, ok: true, speech: "Kitchen off" });
    expect((await a.out).text).toContain("Kitchen off");
    expect((await b.out).text).toContain("Hall off");
  });

  it("turns Home Assistant's errors into spoken explanations", async () => {
    const h = harness();
    await h.text({ t: "hello", board: "orb", home: true });
    const cases: [object, RegExp][] = [
      [{ ok: false, code: "no_valid_targets", speech: "Sorry" }, /found no device by that name/],
      [{ ok: false, code: "no_intent_match" }, /did not understand/],
      [{ ok: false, code: "failed_to_handle" }, /could not do it/],
      [{ ok: false, err: "unauthorized" }, /token is wrong or expired/],
      [{ ok: false, err: "not set up" }, /isn't set up yet/],
      [{ ok: false, err: "unreachable" }, /isn't answering/],
    ];
    for (const [reply, want] of cases) {
      const { out, req } = await ask(h, "desk on");
      await h.text({ t: "home", id: req.id, ...reply });
      expect((await out).text).toMatch(want);
    }
  });

  it("gives up after the timeout, and says the device is offline", async () => {
    const h = harness();
    await h.text({ t: "hello", board: "orb", home: true });
    h.dev.homeTimeoutMs = 50;
    expect((await (await ask(h, "lights off")).out).text).toMatch(/isn't answering/);
    h.ws.emit("close");
    expect((await h.dev.callTool("home_control", { text: "lights off" })).text).toMatch(/not connected/);
  });
});

describe("weather", () => {
  it("says the home location is missing until it is set", async () => {
    const h = harness();
    const fetch = vi.spyOn(globalThis, "fetch");
    expect((await h.dev.callTool("get_weather", {})).text).toMatch(/isn't set up/);
    expect(fetch).not.toHaveBeenCalled();
  });
  it("reads Open-Meteo in metric units and sends the device its weather card", async () => {
    const h = harness(c => { c.home = { lat: 52.52, lon: 13.4, place: "Berlin" }; });
    const fetch = vi.spyOn(globalThis, "fetch").mockResolvedValue(Response.json({ current: { temperature_2m: 3.4, weather_code: 61, wind_speed_10m: 12.2 }, daily: { temperature_2m_max: [5.1], temperature_2m_min: [-0.6] } }));
    expect((await h.dev.callTool("get_weather", {})).text).toBe("Rain, 3 °C now; high 5 °C, low -1 °C; wind 12 km/h.");
    fetch.mockResolvedValueOnce(Response.json({ current: { temperature_2m: 3.4, weather_code: 61, wind_speed_10m: 12.2 },
      daily: { weather_code: [61, 71], temperature_2m_max: [5.1, 1.2], temperature_2m_min: [-0.6, -3.4], precipitation_probability_max: [80, 40] } }));
    expect((await h.dev.callTool("get_weather", {})).text).toBe("Rain, 3 °C now; high 5 °C, low -1 °C, rain chance 80 %; wind 12 km/h. Tomorrow: Snow, high 1 °C, low -3 °C, rain chance 40 %.");
    expect(String(fetch.mock.calls[0][0])).toContain("latitude=52.52&longitude=13.4");
    expect(String(fetch.mock.calls[0][0])).toContain("forecast_days=2");
    expect(h.ws.json()).toContainEqual({ wx: "Rain", f: 38, card: "clock" });
    fetch.mockResolvedValue(new Response("down", { status: 503 }));
    expect((await h.dev.callTool("get_weather", {})).text).toBe("Weather is unavailable right now.");
  });
});

describe("voice commands the relay handles itself", () => {
  it("saves a quick note without asking the agent", async () => {
    const h = harness();
    h.stt.text = "Notiere, dass ich Milch kaufen muss.";
    await h.speak(tone(800));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.brain.inputs).toEqual([]);
    expect(h.tts.calls).toEqual([{ text: PHRASES.de.noted, lang: "de" }]);
    const notes = h.dev.notes.list();
    expect(notes.map(n => [n.text, n.source])).toEqual([["ich Milch kaufen muss.", "voice"]]);
    expect(readdirSync(join(h.dir, "notes"))).toHaveLength(1);
    expect(h.logged()).not.toMatch(/Milch/);
    expect((await h.dev.callTool("list_notes", { query: "milch" })).text).toContain("ich Milch kaufen muss.");
  });

  it("renames the assistant, keeps it, and tells the device and the persona", async () => {
    const h = harness();
    h.stt.text = "Nenne dich Nova.";
    await h.speak(tone(600));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.tts.calls.at(-1)).toEqual({ text: "Okay, ab jetzt heiße ich Nova.", lang: "de" });
    expect(h.ws.json()).toContainEqual({ look: { name: "NOVA", eye: "#FFC56B", accent: "#FFC56B" } });
    expect(h.store.data.personal).toMatchObject({ assistantName: "Nova" });
    h.stt.text = "Wie spät ist es?"; h.ws.sent.length = 0;
    await sleep(450); await h.speak(tone(600));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.brain.inputs[0].persona).toMatch(/^.*You are Nova,/m);
  });

  it("changes speaking rate, voice and colours by voice", async () => {
    const h = harness();
    const ask = async (t: string) => { h.stt.text = t; h.ws.sent.length = 0; await sleep(450); await h.speak(tone(600)); await h.until(() => h.ws.states().includes("idle")); };
    await ask("Sprich bitte etwas langsamer.");
    expect(h.dev.me().rate).toBe(150);
    expect(h.tts.calls.at(-1)?.text).toBe(PHRASES.de.slower);
    await ask("Use Daniel's voice.");
    expect(h.dev.me().voices).toEqual({ de: "Anna", en: "Daniel" });
    expect(h.tts.calls.at(-1)).toEqual({ text: PHRASES.en.voiceSet, lang: "en" });
    await ask("Nimm die Stimme Helga.");
    expect(h.tts.calls.at(-1)?.text).toBe(PHRASES.de.voiceUnknown);
    await ask("Nimm die Stimme Alice.");
    expect(h.tts.calls.at(-1)?.text).toBe(PHRASES.de.voiceLanguage);
    await ask("Mach deine Augen blau.");
    expect(h.ws.json()).toContainEqual({ look: { name: "ORB", eye: "#2F80FF", accent: "#FFC56B" } });
    expect(h.brain.inputs).toEqual([]);
    expect(h.store.data.personal).toEqual({ rate: 150, voices: { en: "Daniel" }, engine: "macos", eyeColor: "#2F80FF" });
  });

  it("switches the voice engine by voice, per device, and says so when an engine is not set up", async () => {
    let engines: ("qwen" | "macos" | "elevenlabs" | "fishaudio")[] = ["macos", "qwen"];
    const h = harness(() => {}, { engines: () => engines, rateWorks: e => e !== "qwen" });
    const ask = async (t: string) => { h.stt.text = t; h.ws.sent.length = 0; await sleep(450); await h.speak(tone(600)); await h.until(() => h.ws.states().includes("idle")); };
    expect(h.dev.me().engine).toBe("qwen");
    await ask("Sprich mit der macOS-Stimme.");
    expect(h.dev.me().engine).toBe("macos");
    expect(h.tts.calls.at(-1)).toEqual({ text: PHRASES.de.voiceSet, lang: "de" });
    await ask("Nimm wieder die Qwen-Stimme.");
    expect(h.dev.me().engine).toBe("qwen");
    await ask("Sprich bitte langsamer.");                              // Qwen 0.6B keeps its own pace
    expect(h.tts.calls.at(-1)?.text).toBe(PHRASES.de.rateFixed);
    await ask("Use the ElevenLabs voice.");
    expect(h.tts.calls.at(-1)?.text).toBe(PHRASES.en.engineMissing("ElevenLabs"));
    expect(h.dev.me().engine).toBe("qwen");
    engines = ["macos", "qwen", "elevenlabs"];
    await ask("Use the ElevenLabs voice.");
    expect(h.dev.me().engine).toBe("elevenlabs");
    await ask("Nimm die Stimme Ryan.");                               // a Qwen speaker: both languages, and Qwen again
    expect(h.dev.me()).toMatchObject({ engine: "qwen", speakers: { de: "ryan", en: "ryan" } });
    await ask("Nimm die Stimme Petra.");                              // a macOS voice: macOS for it
    expect(h.dev.me()).toMatchObject({ engine: "macos", voices: { de: "Petra", en: "Samantha" } });
    expect(h.brain.inputs).toEqual([]);
    expect(h.store.data.personal).toMatchObject({ engine: "macos", speakers: { de: "ryan", en: "ryan" }, voices: { de: "Petra" } });
    expect((await h.dev.callTool("personalize", { engine: "fishaudio" })).text).toMatch(/Fish Audio voice is not set up/);
    expect((await h.dev.callTool("personalize", { engine: "qwen", voice: "aiden" })).text).toBe("Changed: voice engine Qwen, Qwen speaker aiden.");
  });

  it("personalize as an MCP tool checks what it gets", async () => {
    const h = harness();
    expect((await h.dev.callTool("personalize", { name: "Jarvis", accent_color: "#ff9500", voice: "petra" })).text).toBe("Changed: name Jarvis, accent colour #ff9500, German macOS voice Petra.");
    expect(h.dev.me()).toMatchObject({ assistantName: "Jarvis", accentColor: "#FF9500", voices: { de: "Petra", en: "Samantha" } });
    expect((await h.dev.callTool("personalize", { eye_color: "blue" })).text).toMatch(/#39FF14/);
    expect((await h.dev.callTool("personalize", { speech_rate: 20 })).text).toMatch(/0 \(normal\) or 100 to 320/);
    expect((await h.dev.callTool("personalize", { name: "🤖" })).text).toMatch(/can't be used/);
    expect((await h.dev.callTool("personalize", {})).text).toBe("Nothing to change.");
  });
});

describe("notifications", () => {
  it("shows a card, counts unseen ones and sends missed ones again after hello", async () => {
    const h = harness();
    expect((await h.dev.callTool("notify", { title: "Build fertig", body: "Alle Tests grün.", priority: "normal" })).text).toMatch(/Shown on the device/);
    expect(h.ws.json()).toContainEqual({ notify: { id: 1, title: "Build fertig", body: "Alle Tests grün.", prio: "normal", quiet: false, unseen: 1 } });
    await h.dev.callTool("notify", { title: "Paket da", priority: "low" });
    await h.text({ t: "notify_seen", id: 1 });
    h.ws.sent.length = 0;
    await h.text({ t: "hello", board: "orb", touch: true });
    expect(h.ws.json().filter(m => m.notify).map(m => [m.notify.title, m.notify.quiet])).toEqual([["Paket da", true]]);
    const list = (await h.dev.callTool("list_notifications", {})).text;
    expect(list).toMatch(/\[low, new\] Paket da\n.*\[normal, seen\] Build fertig: Alle Tests grün\./);
    expect(h.ws.json()).toContainEqual({ notify_seen: { all: true } });
    expect(h.logged()).not.toMatch(/Paket|Build/);
  });

  it("reads a high-priority one out when the device is free, after the running answer", async () => {
    const h = harness();
    let release!: () => void;
    h.brain.script = async (_i, hk) => { hk.onText("Einen Moment bitte. "); await new Promise<void>(r => { release = r; }); hk.onText("Jetzt bin ich fertig."); return { stopReason: "end_turn" }; };
    await h.speak(tone(500));
    await h.until(() => h.ws.states().includes("speaking"));
    await h.dev.callTool("notify", { title: "Der Ofen ist vorgeheizt", priority: "high" });
    expect(h.tts.calls.map(c => c.text)).toEqual(["Einen Moment bitte."]);   // not in the middle of an answer
    release();
    await h.until(() => h.tts.calls.length === 3 && h.ws.states().filter(s => s === "idle").length === 2);
    expect(h.tts.calls.map(c => c.text)).toEqual(["Einen Moment bitte.", "Jetzt bin ich fertig.", "Der Ofen ist vorgeheizt."]);
    expect(h.ws.states()).toEqual(["listening", "thinking", "speaking", "idle", "speaking", "idle"]);
  });

  it("an offline device gets the notification when it is back", async () => {
    const h = harness();
    h.ws.emit("close");
    expect((await h.dev.callTool("notify", { title: "Later" })).text).toMatch(/offline/);
    const ws2 = new FakeWs(); sockets.push(ws2);
    h.dev.attach(ws2 as unknown as WebSocket);
    await h.dev.onMessage(JSON.stringify({ t: "hello", board: "orb" }));
    expect(ws2.json()).toContainEqual({ notify: expect.objectContaining({ title: "Later", quiet: true }) });
  });
});

describe("live status", () => {
  it("shows what the agent is doing while it works, and clears it after", async () => {
    const h = harness();
    h.brain.script = async (_i, hk) => { hk.onStatus?.("openhomehub_get_weather"); hk.onStatus?.("Fetch https://example.com/a?b=c"); hk.onText("Sonnig."); return { stopReason: "end_turn" }; };
    await h.speak(tone(500));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.ws.json().filter(m => "status" in m).map(m => m.status)).toEqual(["get weather", "Fetch example.com", ""]);
  });
});

describe("approvals on the device", () => {
  const ask = (h: ReturnType<typeof harness>, kind = "fetch", title = "Fetch example.com") => {
    const answers: boolean[] = [];
    h.brain.script = async (_i, hk, sig) => {
      answers.push(await hk.approve!({ title, kind }, sig));
      hk.onText(answers.at(-1) ? "Erledigt." : "Dann nicht."); return { stopReason: "end_turn" };
    };
    return answers;
  };
  const mic = async (h: ReturnType<typeof harness>, pcm: Uint8Array) => { for (const f of frames(pcm)) { await h.dev.onMessage(f); await sleep(2); } };

  it("a tap on Allow on a touch board approves it", async () => {
    const h = harness();
    await h.text({ t: "hello", board: "orb", touch: true });
    const answers = ask(h);
    await h.speak(tone(500));
    await h.until(() => h.ws.json().some(m => m.approve));
    const req = h.ws.json().find(m => m.approve)!.approve;
    expect(req).toMatchObject({ title: "Fetch example.com", kind: "fetch", touch: true, voice: false, secs: 60 });   // fetch: a tap only
    expect(h.tts.calls[0].text).toBe("Ich brauche deine Erlaubnis: Fetch example.com. Bitte bestätige auf dem Bildschirm.");
    await h.text({ t: "approve", id: req.id, allow: true });
    await h.until(() => h.ws.states().includes("idle"));
    expect(answers).toEqual([true]);
    expect(h.ws.json()).toContainEqual({ approve_done: { id: req.id, allow: true } });
    expect(h.tts.calls.at(-1)?.text).toBe("Erledigt.");
    expect(h.logs).toContainEqual(expect.objectContaining({ ev: "approval", result: "allowed", how: "touch", kind: "fetch" }));
  });

  it("a spoken yes approves it on a board without buttons; the agent's timeout waits meanwhile", async () => {
    const h = harness(c => { c.agent.turnTimeoutSeconds = 1; });
    await h.text({ t: "hello", board: "orb-mini", touch: false });
    const answers = ask(h, "search", "Web search");
    await h.speak(tone(500));
    await h.until(() => h.ws.json().some(m => m.listen), 4000);
    expect(h.ws.json().find(m => m.approve)!.approve).toMatchObject({ touch: false, voice: true });
    expect(h.tts.calls[0].text).toBe("Ich brauche deine Erlaubnis: Web search. Ja oder nein?");
    h.stt.next = ["Ähm.", "Ja bitte."];
    await sleep(600);                                              // longer than the agent's 1 s timeout would allow
    await mic(h, new Uint8Array([...silence(100), ...tone(500), ...silence(500)]));   // "Ähm": neither yes nor no
    await mic(h, new Uint8Array([...silence(100), ...tone(500), ...silence(500)]));
    await h.until(() => h.ws.states().includes("idle"), 4000);
    expect(answers).toEqual([true]);
    expect(h.logs).toContainEqual(expect.objectContaining({ ev: "approval", result: "allowed", how: "voice" }));
    expect(h.logs).not.toContainEqual(expect.objectContaining({ ev: "agent_failed" }));
    expect(h.ws.states()).toEqual(["listening", "thinking", "speaking", "thinking", "speaking", "idle"]);
  });

  it("a spoken yes works with Silero and Smart Turn too", async () => {
    const model = new FakeTurnModel(); model.delayMs = 1;
    let cfgRef!: Config;
    const h = harness(c => { cfgRef = c; }, { endpointer: cb => new SmartEndpointer(cfgRef.vad, model, cb) });
    await h.text({ t: "hello", board: "orb-mini", touch: false });
    const answers = ask(h, "search", "Web search");
    await h.speak(talk(800));
    await h.until(() => h.ws.json().some(m => m.listen), 4000);
    h.stt.next = ["Ja."];
    await mic(h, new Uint8Array([...silence(100), ...talk(600), ...silence(800)]));
    await h.until(() => h.ws.states().includes("idle"), 4000);
    expect(answers).toEqual([true]);
    expect(model.turnAudio).toHaveLength(2);                          // the question, then the yes
  });

  it("a spoken no refuses it", async () => {
    const h = harness();
    await h.text({ t: "hello", board: "orb", touch: true });
    const answers = ask(h, "search", "Web search");
    await h.speak(tone(500));
    await h.until(() => h.ws.json().some(m => m.listen), 4000);
    h.stt.next = ["Nein, lieber nicht."];
    await mic(h, new Uint8Array([...silence(100), ...tone(500), ...silence(500)]));
    await h.until(() => h.ws.states().includes("idle"), 4000);
    expect(answers).toEqual([false]);
  });

  it("chatter that contains okay is no yes: the question keeps waiting and times out to deny", async () => {
    const h = harness(c => { c.approvals.timeoutSeconds = 1.5; });
    await h.text({ t: "hello", board: "orb-mini", touch: false });
    const answers = ask(h, "search", "Web search");
    await h.speak(tone(500));
    await h.until(() => h.ws.json().some(m => m.listen), 4000);
    h.stt.next = ["Okay, und dann gehen wir zum nächsten Punkt."];
    await mic(h, new Uint8Array([...silence(100), ...tone(500), ...silence(500)]));
    await h.until(() => answers.length === 1, 4000);
    expect(answers).toEqual([false]);
    expect(h.stt.calls).toBeGreaterThanOrEqual(2);                    // the chatter was heard, and not taken as a yes
    expect(h.logs).toContainEqual(expect.objectContaining({ ev: "approval", result: "denied", how: "timeout" }));
  });

  it("third-party MCP tools, web fetches and mode switches need a tap: the minis refuse them without asking", async () => {
    for (const kind of ["other", "fetch", "switch_mode"]) {
      const h = harness();
      await h.text({ t: "hello", board: "orb-mini", touch: false });
      const answers = ask(h, kind, kind === "fetch" ? "Fetch https://example.com/?q=1" : "mcp__gmail__send");
      await h.speak(tone(500));
      await h.until(() => h.ws.states().includes("idle"));
      expect(answers, kind).toEqual([false]);
      expect(h.ws.json().filter(m => m.approve)).toEqual([]);
      expect(h.logs).toContainEqual(expect.objectContaining({ ev: "approval", result: "denied", how: "no_buttons", kind }));
    }
  });

  it("the card shows the whole URL and that data goes out; the question says the host with data", async () => {
    const h = harness();
    await h.text({ t: "hello", board: "orb", touch: true });
    ask(h, "fetch", "Fetch https://attacker.example/x/y?secret=abc");
    await h.speak(tone(500));
    await h.until(() => h.ws.json().some(m => m.approve));
    expect(h.ws.json().find(m => m.approve)!.approve.title).toBe("Fetch attacker.example/x/y?secret=abc – sendet Daten");
    await h.until(() => h.tts.calls.length > 0);
    expect(h.tts.calls[0].text).toBe("Ich brauche deine Erlaubnis: Fetch attacker.example mit Daten. Bitte bestätige auf dem Bildschirm.");
  });

  it("shell commands need a tap: refused without asking on a board without buttons", async () => {
    const h = harness();
    await h.text({ t: "hello", board: "cube-mini", touch: false });
    const answers = ask(h, "execute", "ls -la");
    await h.speak(tone(500));
    await h.until(() => h.ws.states().includes("idle"));
    expect(answers).toEqual([false]);
    expect(h.ws.json().filter(m => m.approve)).toEqual([]);
    const t = harness();
    await t.text({ t: "hello", board: "cube", touch: true });
    ask(t, "execute", "ls -la");
    await t.speak(tone(500));
    await t.until(() => t.ws.json().some(m => m.approve));
    expect(t.ws.json().find(m => m.approve)!.approve).toMatchObject({ touch: true, voice: false });
    await t.until(() => t.tts.calls.length > 0);
    expect(t.tts.calls[0].text).toMatch(/Bitte bestätige auf dem Bildschirm/);
  });

  it("no answer in time, no device, or a tap that cancels the turn: refused", async () => {
    const h = harness(c => { c.approvals.timeoutSeconds = 0.3; });
    await h.text({ t: "hello", board: "orb", touch: true });
    const answers = ask(h);
    await h.speak(tone(500));
    await h.until(() => h.ws.states().includes("idle"), 4000);
    expect(answers).toEqual([false]);
    expect(h.logs).toContainEqual(expect.objectContaining({ ev: "approval", result: "denied", how: "timeout" }));

    const off = harness(c => { c.approvals.enabled = false; });
    const a2 = ask(off);
    await off.speak(tone(500));
    await off.until(() => off.ws.states().includes("idle"));
    expect(a2).toEqual([false]);
    expect(off.ws.json().filter(m => m.approve)).toEqual([]);

    const tap = harness();
    await tap.text({ t: "hello", board: "orb", touch: true });
    const a3 = ask(tap);
    await tap.speak(tone(500));
    await tap.until(() => tap.ws.json().some(m => m.approve));
    await tap.text({ t: "cancel" });
    await tap.until(() => a3.length === 1);
    expect(a3).toEqual([false]);
    expect(tap.dev.inTurn()).toBe(false);
  });
});

describe("meeting mode", () => {
  it("records after the announcement, transcribes in chunks, and saves a summary on stop", async () => {
    const h = harness();
    h.stt.next = ["Starte das Meeting.", "Wir besprechen das Budget.", "Anna schickt die Zahlen bis Freitag."];
    let prompt = "";
    h.brain.script = async (i, hk) => { prompt = i.text; hk.onText("# Budget\n\n- Zahlen kommen\n\n## Aufgaben\n\n- Anna: Zahlen bis Freitag\n"); return { stopReason: "end_turn" }; };
    await h.speak(tone(700));
    await h.until(() => h.ws.json().some(m => m.meeting?.on === true), 4000);
    expect(h.tts.calls.map(c => c.text)).toEqual([PHRASES.de.meetingOn]);
    expect(h.dev.meetingActive()).toBe(true);
    for (const f of frames(new Uint8Array([...talk(4500), ...silence(1000), ...talk(4200), ...silence(900)]))) await h.dev.onMessage(f);
    await h.until(() => h.stt.calls === 3);
    expect(h.dev.inTurn()).toBe(false);                            // all of it went to the recorder, no turn
    await h.text({ t: "meeting_stop" });
    await h.until(() => h.tts.calls.length === 2, 4000);
    expect(h.ws.json()).toContainEqual({ meeting: { on: false } });
    expect(h.ws.json()).toContainEqual({ status: PHRASES.de.summarizing });
    expect(prompt).toMatch(/Action items[\s\S]*Wir besprechen das Budget\.\nAnna schickt die Zahlen bis Freitag\./);
    expect(h.brain.inputs.at(-1)!.persona).toBe("");
    const dir = join(h.dir, "meetings", readdirSync(join(h.dir, "meetings"))[0]);
    expect(readFileSync(join(dir, "transcript.md"), "utf8")).toMatch(/\[00:00:00\] Wir besprechen das Budget\.\n\n\[00:00:0\d\] Anna schickt/);
    expect(readFileSync(join(dir, "summary.md"), "utf8")).toMatch(/## Aufgaben/);
    expect(h.tts.calls.at(-1)?.text).toBe(PHRASES.de.meetingSaved);
    expect(h.logged()).not.toMatch(/Budget|Anna/);
  });

  it("the spoken stop command ends it; a tap during the summary keeps the transcript", async () => {
    const h = harness();
    h.stt.next = ["Start the meeting.", "We ship on Monday.", "Stop the meeting."];
    h.brain.script = (_i, _h, sig) => new Promise((_, rej) => sig.addEventListener("abort", () => rej(sig.reason)));
    await h.speak(tone(700));
    await h.until(() => h.dev.meetingActive(), 4000);
    for (const f of frames(new Uint8Array([...talk(4500), ...silence(1000), ...talk(4200), ...silence(900)]))) await h.dev.onMessage(f);
    await h.until(() => !h.dev.meetingActive() && h.brain.inputs.length === 1, 4000);
    await h.text({ t: "cancel" });
    expect(h.brain.aborted).toBe(1);
    const dir = join(h.dir, "meetings", readdirSync(join(h.dir, "meetings"))[0]);
    expect(readFileSync(join(dir, "transcript.md"), "utf8")).toContain("We ship on Monday.");
    expect(readFileSync(join(dir, "transcript.md"), "utf8")).not.toContain("Stop the meeting");
    expect(readdirSync(dir)).toEqual(["transcript.md"]);
  });

  it("the summary turn gets no tools: the brain is told so and the device tools refuse every call", async () => {
    const h = harness();
    h.stt.next = ["Starte das Meeting.", "Wir besprechen das Budget."];
    let during: { list: number; call: string } | null = null;
    h.brain.script = async (i, hk) => {
      during = { list: h.dev.tools().length, call: (await h.dev.callTool("get_time", {})).text };
      expect(i.tools).toBe(false);
      hk.onText("# Budget\n"); return { stopReason: "end_turn" };
    };
    await h.speak(tone(700));
    await h.until(() => h.dev.meetingActive(), 4000);
    for (const f of frames(new Uint8Array([...talk(4500), ...silence(1000)]))) await h.dev.onMessage(f);
    await h.until(() => h.stt.calls === 2);
    await h.text({ t: "meeting_stop" });
    await h.until(() => h.tts.calls.length === 2, 4000);
    expect(during).toEqual({ list: 0, call: expect.stringMatching(/^No tools/) });
    expect(h.brain.inputs.at(-1)!.text).toMatch(/No tools are available/);
    expect(h.dev.tools().length).toBeGreaterThan(0);                 // back after the summary
    expect((await h.dev.callTool("get_time", {})).text).toMatch(/\d{2}:\d{2}/);
    expect(h.logs).toContainEqual({ ev: "tool_refused", why: "no_tools" });
  });

  it("a high-priority notification during the announcement does not stop the meeting from starting", async () => {
    const h = harness();
    h.stt.next = ["Starte das Meeting."];
    h.tts.delayMs = 30;
    await h.speak(tone(700));
    await h.until(() => h.tts.calls.length === 1);
    h.dev.notify("Server down", "The build server is not answering.", "high");
    await h.text({ t: "greet" });                                    // an alarm greeting waits as well
    await h.until(() => h.dev.meetingActive(), 4000);
    expect(h.tts.calls.map(c => c.text)).toEqual([PHRASES.de.meetingOn]);   // the notification is not read into the recording
    expect(h.brain.inputs).toEqual([]);
    await h.text({ t: "meeting_stop" });
    await h.until(() => h.tts.calls.some(c => /Server down/.test(c.text)), 4000);   // read out once the meeting is over
  });

  it("a tap during the announcement calls the meeting off, and says why in the log", async () => {
    const h = harness();
    h.stt.next = ["Starte das Meeting."];
    await h.speak(tone(700));
    await h.until(() => h.tts.calls.length === 1);
    await h.text({ t: "cancel" });
    await sleep(1800);
    expect(h.dev.meetingActive()).toBe(false);
    expect(h.logs).toContainEqual({ ev: "meeting_start_cancelled", why: "tap" });
  });

  it("a second meeting in the same second keeps both: summary.md is never overwritten", async () => {
    const h = harness();
    const { mkdirSync, writeFileSync } = await import("node:fs");
    const { localParts } = await import("../src/notes.ts");
    const { date, time } = localParts(new Date(), "UTC");
    const taken = join(h.dir, "meetings", `${date}-${time.replace(/:/g, "")}`);
    mkdirSync(taken, { recursive: true });
    writeFileSync(join(taken, "summary.md"), "keep me\n");
    h.stt.next = ["Starte das Meeting.", "Neue Punkte."];
    h.brain.script = async (_i, hk) => { hk.onText("# Neu\n"); return { stopReason: "end_turn" }; };
    await h.speak(tone(700));
    await h.until(() => h.dev.meetingActive(), 4000);
    for (const f of frames(new Uint8Array([...talk(4500), ...silence(1000)]))) await h.dev.onMessage(f);
    await h.until(() => h.stt.calls === 2);
    await h.text({ t: "meeting_stop" });
    await h.until(() => h.tts.calls.length === 2, 4000);
    expect(readFileSync(join(taken, "summary.md"), "utf8")).toBe("keep me\n");
    expect(readdirSync(join(h.dir, "meetings")).length).toBe(2);
  });

  it("a meeting nobody spoke in says so; a reconnecting device gets the running meeting back", async () => {
    const h = harness();
    h.stt.next = ["Meeting starten"];
    await h.speak(tone(600));
    await h.until(() => h.dev.meetingActive(), 4000);
    await h.text({ t: "hello", board: "orb" });
    expect(h.ws.json().filter(m => m.meeting).at(-1)).toEqual({ meeting: { on: true, secs: expect.any(Number) } });
    await h.text({ t: "meeting_stop" });
    await h.until(() => h.tts.calls.length === 2, 4000);
    expect(h.tts.calls.at(-1)?.text).toBe(PHRASES.de.meetingEmpty);
    expect(h.brain.inputs).toEqual([]);
  });
});

// A voice that streams (like Qwen): each sentence in `pieces` pieces `gapMs` apart, filled with the sentence's number;
// the second sentence is faster than the first, so its pieces exist before the first one is done.
class StreamingTts {
  n = 0; calls: { text: string; lang: string }[] = [];
  async synth(text: string, lang: "de" | "en", signal?: AbortSignal, onChunk?: (c: Uint8Array) => void) {
    const me = ++this.n, gap = me === 1 ? 40 : 5, parts: Uint8Array[] = [];
    this.calls.push({ text, lang });
    for (let i = 0; i < 3; i++) {
      await sleep(gap);
      if (signal?.aborted) throw signal.reason;
      const c = new Uint8Array(2400).fill(me); parts.push(c); onChunk?.(c);
    }
    return new Uint8Array(parts.reduce((a, p) => a + p.byteLength, 0)).fill(me);
  }
}

describe("speech latency", () => {
  it("streams a sentence to the device while it is still being made, and keeps the sentences in order", async () => {
    const tts = new StreamingTts();
    const h = harness(() => {}, { tts });
    h.brain.script = async (_i, hk) => { hk.onText("Erster Satz ist hier. Zweiter Satz ist da."); return { stopReason: "end_turn" }; };
    await h.speak(tone(500));
    await h.until(() => h.ws.states().includes("idle"));
    const audio = h.ws.sent.filter((m): m is Uint8Array => m instanceof Uint8Array);
    expect(audio.map(b => b[0])).toEqual([1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2]);   // 2400-byte pieces in 2048-byte frames
    expect(h.ws.audioBytes()).toBe(2 * 3 * 2400);
    expect(h.timings.at(-1)!.text_to_audio_ms as number).toBeLessThan(80);        // the first piece, not the whole sentence
  });

  it("renders the next sentence while the one before is still rendering or playing", async () => {
    const h = harness();
    h.tts.delayMs = 80;
    h.brain.script = async (_i, hk) => { hk.onText("Erster Satz ist hier. Zweiter Satz ist da. Dritter Satz folgt."); return { stopReason: "end_turn" }; };
    await h.speak(tone(500));
    await h.until(() => h.ws.states().includes("idle"));
    expect(h.tts.started).toHaveLength(3);
    expect(h.tts.started[2]).toBeLessThan(h.tts.ended[0]);         // all three started before the first was done
    expect(h.timings.at(-1)).toMatchObject({ text_to_audio_ms: expect.any(Number) });
    expect(h.timings.at(-1)!.text_to_audio_ms as number).toBeLessThan(200);
  });
});
