// Bots: the #openhomehub tag, discovery (ACP config option updates, the watcher fallback, the probe), the train ->
// deliver -> activate life of a bot, per-bot routing, rename, delete and the device's model limit. With fakes for the
// trainer, Hex, the voice and the agent (FakeBrain, or the fake ACP agent over stdio).
import { createPublicKey, generateKeyPairSync, verify } from "node:crypto";
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import type { WebSocket } from "ws";
import { afterEach, describe, expect, it } from "vitest";
import { BotRegistry, botsFromSession, DEFAULT_BOT, parseTag, wakeLimit, type BotEvent, type TrainJob, type Trainer, type WakeModel } from "../src/bots.ts";
import { AcpBrain, type Brain } from "../src/brain.ts";
import { defaults, type AgentConfig } from "../src/config.ts";
import { BotDiscovery, probeAgents } from "../src/discovery.ts";
import { Firmware } from "../src/firmware.ts";
import { Household, type BrainOptions } from "../src/household.ts";
import { launchPlan } from "../src/scope.ts";
import { createServer } from "../src/server.ts";
import type { AddressInfo } from "node:net";
import { crc32 } from "node:zlib";
import { defaultModel, importModel, MODELS_DIR, STORE, storeImage, wakeManifest } from "../src/wakeword.ts";
import { CLIP_KEEP, PersonalSamples, wav } from "../src/wakeclips.ts";
import { FakeBrain, FakeStt, FakeTts, FakeWs, sleep } from "./fakes.ts";
import { frames, silence, talk } from "./fixtures.ts";

const AGENT = resolve(import.meta.dirname, "fake-agent.ts");
const KITCHEN = "kitchen-token-0123456789", KIDS = "kids-room-token-0123456789";
let dirs: string[] = [], closers: (() => unknown)[] = [];
afterEach(async () => {
  for (const c of closers.reverse()) await c();
  for (const d of dirs) rmSync(d, { recursive: true, force: true });
  dirs = []; closers = [];
});
const tmp = () => { const d = mkdtempSync(join(tmpdir(), "bots-test-")); dirs.push(d); return d; };
const until = async (pred: () => boolean, ms = 4000) => { for (const t0 = Date.now(); !pred(); await sleep(5)) if (Date.now() - t0 > ms) throw new Error("timed out"); };
const { privateKey: KEY } = generateKeyPairSync("ed25519");

describe("bots: the #openhomehub tag", () => {
  it("reads the tag, an optional wake word and language", () => {
    expect(parseTag("Kitchen helper #openhomehub")).toEqual({});
    expect(parseTag("#openhomehub:Kira")).toEqual({ wake: "Kira" });
    expect(parseTag("Helps with homework #openhomehub:Hey_Kira:en.")).toEqual({ wake: "Hey Kira", lang: "en" });
    expect(parseTag("#OpenHomeHub:Lena:de")).toEqual({ wake: "Lena", lang: "de" });
    expect(parseTag("no tag here")).toBeNull();
    expect(parseTag("#openhomehubish")).toBeNull();
    expect(parseTag(undefined)).toBeNull();
  });
  it("finds bots among the session's agents; built-in agents and untagged ones never are bots", () => {
    const found = botsFromSession([{ id: "mode", name: "Agent", category: "mode", type: "select", currentValue: "build", options: [
      { group: "builtin", name: "Built in", options: [{ value: "build", name: "Build", description: "The default agent #openhomehub" }, { value: "plan", name: "Plan", description: null }] },
      { group: "mine", name: "Mine", options: [
        { value: "kira", name: "kira", description: "Homework help #openhomehub" },
        { value: "chef", name: "chef", description: "Recipes #openhomehub:Koch" },
        { value: "news_bot", name: "news_bot", description: "Headlines #openhomehub::en" },
        { value: "review", name: "review", description: "Code review" },
        { value: "orb", name: "orb", description: "OpenHomeHub voice assistant #openhomehub" },
      ] },
    ] }]);
    expect(found).toEqual([{ agent: "kira", wake: "Kira" }, { agent: "chef", wake: "Koch" }, { agent: "news_bot", wake: "News bot", lang: "en" }]);
    // The older modes list, and an agent that offers neither.
    expect(botsFromSession(null, { currentModeId: "build", availableModes: [{ id: "lena", name: "Lena", description: "#openhomehub" }] })).toEqual([{ agent: "lena", wake: "Lena" }]);
    expect(botsFromSession([], null)).toBeNull();
  });
  it("lets a bot's agent do only what the orb may on a device (OpenCode appends permissions, the last match wins)", async () => {
    const cfg = { ...defaults("/x").agent, command: ["opencode", "acp"], env: { OPENCODE_CONFIG_CONTENT: JSON.stringify({ agents: { orb: { permissions: [{ action: "*", resource: "*", effect: "deny" }, { action: "openhomehub_*", resource: "*", effect: "allow" }] } } }) },
                  mcpScope: "inherit" as const, bot: "kira" };
    const plan = await launchPlan(cfg);
    const content = JSON.parse(plan.env.OPENCODE_CONFIG_CONTENT);
    expect(content.agents.kira.permissions).toEqual(content.agents.orb.permissions);
    expect(JSON.parse((await launchPlan({ ...cfg, bot: undefined })).env.OPENCODE_CONFIG_CONTENT).agents.kira).toBeUndefined();
  });
});

describe("bots: discovery", () => {
  const agentCfg = (dir: string, modes: object[]): AgentConfig => ({ ...defaults(dir).agent, command: [process.execPath, AGENT], cwd: join(dir, "ws"), mcpScope: "inherit",
    env: { FAKE_AGENT_MODES: JSON.stringify(modes), FAKE_AGENT_LOG: join(dir, "agent.log") } });

  it("a running agent's session/new and config_option_update report adds, renames and removals; a bot's session runs its agent", async () => {
    const dir = tmp(), seen: unknown[] = [];
    const cfg = agentCfg(dir, [{ value: "kira", name: "kira", description: "#openhomehub" }, { value: "build", name: "Build" }]);
    const opts = { idleMs: 60_000, mcp: { url: "http://127.0.0.1:9/mcp", token: "t" }, savedSession: () => "", saveSession: () => {}, log: () => {}, agents: (f: unknown) => seen.push(f) };
    const brain = new AcpBrain(cfg, opts); closers.push(() => brain.close());
    const ask = async (b: AcpBrain, text: string) => { let out = ""; await b.turn({ text, persona: "", context: "" }, { onText: c => { out += c; }, onDenied: () => {} }, new AbortController().signal); return out; };
    await ask(brain, "say:hi");
    expect(seen.at(-1)).toEqual([{ agent: "kira", wake: "Kira" }]);
    await ask(brain, 'agents:[{"value":"kira","name":"kira","description":"#openhomehub:Kiara"},{"value":"lena","name":"lena","description":"#openhomehub"}]');
    expect(seen.at(-1)).toEqual([{ agent: "kira", wake: "Kiara" }, { agent: "lena", wake: "Lena" }]);
    await ask(brain, 'agents:[{"value":"build","name":"Build"}]');
    expect(seen.at(-1)).toEqual([]);
    // A bot's brain switches its sessions to the bot's agent.
    const bot = new AcpBrain({ ...cfg, bot: "kira" }, opts); closers.push(() => bot.close());
    expect(await ask(bot, "mode")).toBe("mode kira");
    expect(await ask(brain, "mode")).toBe("mode build");
  });

  it("the probe asks OpenCode once and deletes its session", async () => {
    const dir = tmp();
    expect(await probeAgents(agentCfg(dir, [{ value: "kira", name: "kira", description: "Homework #openhomehub" }]))).toEqual([{ agent: "kira", wake: "Kira" }]);
    const log = readFileSync(join(dir, "agent.log"), "utf8").trim().split("\n").map(l => JSON.parse(l));
    expect(log.map(e => e.m)).toEqual(["new", "delete"]);
  });

  it("the watcher probes after a change in the agents folder; a failed probe removes nothing", { timeout: 40_000, retry: 2 }, async () => {  // real FSEvents under a loaded parallel run
    const dir = tmp(), cfgDir = join(dir, "opencode"), agents = join(cfgDir, "agents");
    mkdirSync(agents, { recursive: true });
    let list: { agent: string; wake: string }[] | Error = [];
    const synced: unknown[] = [], logs: Record<string, unknown>[] = [];
    let probes = 0;
    const disc = new BotDiscovery({ probe: async () => { probes++; if (list instanceof Error) throw list; return list; }, onFound: f => synced.push(f), log: e => logs.push(e as Record<string, unknown>),
                                    paths: [cfgDir, join(dir, "missing")], debounceMs: 50, intervalMs: 0 });
    closers.push(() => disc.close());
    await disc.start();
    expect([probes, synced]).toEqual([1, [[]]]);
    await sleep(500);                                                       // FSEvents drops events before its stream is up
    list = [{ agent: "kira", wake: "Kira" }];
    writeFileSync(join(agents, "kira.md"), '---\ndescription: "Homework #openhomehub"\nmode: primary\n---\nYou are Kira.\n');
    await until(() => synced.length === 2, 15_000);                        // FSEvents can lag on a busy Mac
    expect(synced.at(-1)).toEqual([{ agent: "kira", wake: "Kira" }]);
    list = new Error("opencode not found");
    rmSync(join(agents, "kira.md"));
    await until(() => logs.some(l => l.ev === "bots_probe_failed"), 15_000);
    expect(synced.length).toBe(2);                                          // nothing removed
  });

  // The filter on its own, with a fake watcher: real FSEvents can deliver late or nameless events under load.
  it("only agent files and config files start a probe", async () => {
    let emit: (name: string) => void = () => {};
    const fakeWatch = ((_p: string, _o: unknown, cb: (ev: string, name: string) => void) => {
      emit = n => cb("change", n);
      return { close() {}, on() { return this; } };
    }) as unknown as typeof import("node:fs").watch;
    const dir = tmp();
    let probes = 0;
    const disc = new BotDiscovery({ probe: async () => { probes++; return []; }, onFound: () => {}, log: () => {},
                                    paths: [dir], debounceMs: 10, intervalMs: 0, watch: fakeWatch });
    closers.push(() => disc.close());
    await disc.start();
    for (const n of ["notes.txt", "agents/kira.txt", "themes/x.json", "agentsx/kira.md"]) emit(n);
    await sleep(60);
    expect(probes).toBe(1);
    for (const n of ["agents/kira.md", "agent/nova.md", "opencode.json", "opencode.jsonc", "config.json"]) {
      emit(n); await until(() => probes > 1, 1000); probes = 1;
    }
  });
});

// A registry with a fake trainer: each job waits until the test lets it finish (or fail).
type Pending = { job: TrainJob; signal: AbortSignal; done(quality?: WakeModel["quality"], reuse?: WakeModel): void; fail(e: string): void };
function registry(dir = tmp()) {
  const pending: Pending[] = [], events: BotEvent[] = [];
  const modelsDir = join(dir, "models");
  let n = 0;
  const train: Trainer = (job, signal) => new Promise((res, rej) => {
    const file = join(modelsDir, `m${++n}.tflite`);
    mkdirSync(modelsDir, { recursive: true }); writeFileSync(file, `model ${job.wake}`);
    const id = (job.agent + n).padEnd(16, "0").slice(0, 16).replace(/[^0-9a-f]/g, "a");
    signal.addEventListener("abort", () => rej(new Error("aborted")));
    pending.push({ job, signal, done: (quality, reuse) => res({ id: reuse?.id ?? id, file: reuse?.file ?? file, size: 10, sha256: "0".repeat(64), sig: "ab".repeat(64), cutoff: 247, window: 5, arena: 0, ...(quality ? { quality } : {}) }), fail: e => rej(new Error(e)) });
  });
  let onEvent = (_e: BotEvent) => {};
  const reg = new BotRegistry({ dir, defaultModel: defaultModel(modelsDir, KEY, DEFAULT_BOT), defaultLanguage: "de", train, emit: e => { events.push(e); onEvent(e); } });
  closers.push(() => reg.close());
  return { reg, pending, events, dir, listen: (f: (e: BotEvent) => void) => { onEvent = f; } };
}

describe("bots: the registry", () => {
  it("keeps a bot that cannot fit in flash out of the other bots' update", async () => {
    const { reg, pending } = registry();
    const fits = "ä".repeat(24), tooLong = fits + "a";
    reg.sync([{ agent: tooLong, wake: "Nova" }, { agent: fits, wake: "Kira" }]);
    await until(() => pending.length === 1);
    expect(pending[0].job.agent).toBe(fits);
    expect(reg.get(tooLong)?.failed?.error).toMatch(/48/);
    pending[0].done();
    await until(() => reg.usable(fits));
    expect(reg.wantFor("left", null, 3, new Set()).models.map(m => m.bot)).toEqual([DEFAULT_BOT, fits]);
  });

  it("keeps an offline device's confirmed version through multiple renames until it upgrades", async () => {
    const { reg, pending, dir } = registry();
    const train = async (wake: string) => {
      const index = pending.length;
      reg.sync([{ agent: "kira", wake }]);
      await until(() => pending.length > index);
      pending[index].done();
      await until(() => reg.get("kira")?.models.at(-1)?.wake === wake);
      return reg.get("kira")!.models.at(-1)!;
    };
    const first = await train("Kira");
    reg.confirm("left", new Set([first.id]));
    reg.confirm("right", new Set([first.id]));
    await train("Kiara");
    const newest = await train("Nova");
    reg.confirm("left", new Set([newest.id]));
    reg.close();
    const after = registry(dir).reg;
    const wants = after.wantFor("right", null, 6, new Set([first.id]));
    expect(wants.models.filter(m => m.bot === "kira").map(m => m.id)).toEqual([first.id, newest.id]);
    expect(after.botOfModel(first.id)).toBe("kira");
    expect(existsSync(first.file)).toBe(true);
    after.confirm("right", new Set([newest.id]));
    expect(after.botOfModel(first.id)).toBeNull();
    expect(existsSync(first.file)).toBe(false);
  });

  it("keeps a model file when a rejected retraining produced the same bytes", async () => {
    const { reg, pending, events } = registry();
    reg.sync([{ agent: "kira", wake: "Kira" }]);
    await until(() => pending.length === 1);
    pending[0].done({ recall: 0.9, faPerHour: 0, nearMiss: 0 });
    await until(() => reg.usable("kira"));
    const first = reg.get("kira")!.models[0];
    expect(reg.retrain("kira")).toBe(true);
    await until(() => pending.length === 2);
    pending[1].done(undefined, first);
    await until(() => events.some(e => e.ev === "bot_retrain_kept_old"));
    expect(existsSync(first.file)).toBe(true);
  });

  it("persists a confirmed retraining without announcing the same word again", async () => {
    const { reg, pending, dir } = registry();
    reg.sync([{ agent: "kira", wake: "Kira" }]);
    await until(() => pending.length === 1);
    pending[0].done();
    await until(() => reg.usable("kira"));
    const bot = reg.get("kira")!;
    reg.confirm("left", new Set([bot.models[0].id]));
    expect(reg.retrain("kira")).toBe(true);
    await until(() => pending.length === 2);
    pending[1].done();
    await until(() => bot.models.length === 2);
    const id = bot.models[1].id;
    expect(reg.confirm("left", new Set([id]))).toEqual([]);
    reg.close();
    expect(registry(dir).reg.get("kira")!.ready.left).toBe(id);
  });

  it("trains one name at a time, keeps the old model while a new wake word trains, and removes a gone bot with its model", async () => {
    const { reg, pending, events } = registry();
    reg.sync([{ agent: "kira", wake: "Kira" }, { agent: "chef", wake: "Koch", lang: "en" }]);
    await until(() => pending.length === 1);
    expect(pending[0].job).toEqual({ agent: "kira", wake: "Kira", lang: "de" });
    expect(reg.wantFor("k", null, 6, new Set()).models.map(m => m.bot)).toEqual([DEFAULT_BOT]);   // not active before training
    pending[0].done();
    await until(() => pending.length === 2);
    expect(pending[1].job).toEqual({ agent: "chef", wake: "Koch", lang: "en" });
    pending[1].fail("espeak-ng is missing");
    await until(() => events.some(e => e.ev === "bot_train_failed"));
    expect(reg.get("chef")!.failed!.error).toBe("espeak-ng is missing");
    const kira1 = reg.get("kira")!.models[0];
    expect(reg.wantFor("k", null, 6, new Set()).models.map(m => [m.bot, m.wake])).toEqual([[DEFAULT_BOT, "Okay Nabu"], ["kira", "Kira"]]);

    // Rename: the old model stays until the device loaded the new one.
    reg.sync([{ agent: "kira", wake: "Kiara" }, { agent: "chef", wake: "Koch", lang: "en" }]);
    await until(() => pending.length === 3);
    expect(reg.wantFor("k", null, 6, new Set([kira1.id])).models.map(m => m.wake)).toEqual(["Okay Nabu", "Kira"]);
    pending[2].done();
    await until(() => reg.get("kira")!.models.length === 2);
    const kira2 = reg.get("kira")!.models[1];
    expect(reg.wantFor("k", null, 6, new Set([kira1.id])).models.map(m => m.wake)).toEqual(["Okay Nabu", "Kira", "Kiara"]);
    expect(reg.confirm("k", new Set([kira1.id, kira2.id])).map(b => b.wake)).toEqual(["Kiara"]);
    expect(reg.wantFor("k", null, 6, new Set([kira1.id, kira2.id])).models.map(m => m.wake)).toEqual(["Okay Nabu", "Kiara"]);

    // Gone from OpenCode: removed, its model files deleted; a training in progress stops.
    reg.sync([{ agent: "lena", wake: "Lena" }]);
    await until(() => pending.length === 4);
    reg.sync([]);
    expect(pending[3].signal.aborted).toBe(true);
    expect(events.filter(e => e.ev === "bot_removed").map(e => "agent" in e && e.agent)).toEqual(["kira", "chef", "lena"]);
    expect(existsSync(kira2.file)).toBe(false);
    expect(reg.wantFor("k", null, 6, new Set()).models.map(m => m.bot)).toEqual([DEFAULT_BOT]);
  });

  it("refuses a wake word it cannot train, and survives a restart with its models and confirmations", async () => {
    const r1 = registry();
    r1.reg.sync([{ agent: "kira", wake: "Kira" }, { agent: "x", wake: "K9!" }]);
    expect(r1.reg.get("x")!.failed!.error).toMatch(/not a wake word/);
    await until(() => r1.pending.length === 1); r1.pending[0].done();
    await until(() => r1.reg.usable("kira"));
    const id = r1.reg.get("kira")!.models[0].id;
    r1.reg.confirm("k", new Set([id]));
    r1.reg.close();
    const r2 = registry(r1.dir);
    expect(r2.reg.get("kira")!.models[0].id).toBe(id);
    expect(r2.reg.confirm("k", new Set([id]))).toEqual([]);                 // already announced there
    await sleep(20);
    expect(r2.pending.length).toBe(0);                                      // nothing to train again
  });

  it("gives each device its limit of models, the default bot first; devices[].bots chooses the others", async () => {
    const { reg, pending } = registry();
    reg.sync(["anna", "bert", "carl", "dora"].map(a => ({ agent: a, wake: a[0].toUpperCase() + a.slice(1) })));
    for (let i = 0; i < 4; i++) { await until(() => pending.length === i + 1); pending[i].done(); }
    await until(() => reg.usable("dora"));
    const mini = reg.wantFor("k", null, wakeLimit("orb-mini"), new Set());
    expect(mini.models.map(m => m.bot)).toEqual([DEFAULT_BOT, "anna", "bert"]);
    expect(mini.skipped).toEqual(["Carl", "Dora"]);
    expect(reg.wantFor("k", ["dora"], wakeLimit("orb-mini"), new Set()).models.map(m => m.bot)).toEqual([DEFAULT_BOT, "dora"]);
    expect(wakeLimit("orb", 2)).toBe(2);                                    // the device's own count, if smaller
    expect(wakeLimit("cube")).toBe(6);
  });

  it("imports and signs a model the way the device checks it", () => {
    const dir = tmp();
    const m = importModel(join(MODELS_DIR, "okay_nabu.tflite"), join(MODELS_DIR, "okay_nabu.json"), "orb", dir, KEY);
    expect([m.size, m.cutoff, m.window, m.arena, m.wake]).toEqual([60264, 247, 5, 26080, "Okay Nabu"]);
    expect(verify(null, Buffer.from(wakeManifest({ ...m, bot: "orb" })), createPublicKey(KEY), Buffer.from(m.sig, "hex"))).toBe(true);
    expect(verify(null, Buffer.from(wakeManifest({ ...m, bot: "kira" })), createPublicKey(KEY), Buffer.from(m.sig, "hex"))).toBe(false);
    writeFileSync(join(dir, "bad.tflite"), "x".repeat(2000));
    expect(() => importModel(join(dir, "bad.tflite"), join(MODELS_DIR, "okay_nabu.json"), "orb", dir, KEY)).toThrow(/not a TFLite model/);
  });
});

describe("bots: the device's model store", () => {
  it("lays out the first flash image the way wake_store.cpp reads it", () => {
    const m = importModel(join(MODELS_DIR, "okay_nabu.tflite"), join(MODELS_DIR, "okay_nabu.json"), "orb", tmp(), KEY);
    const bytes = readFileSync(m.file);
    const img = Buffer.from(storeImage([{ ...m, bot: "orb", bytes }], 0x80000));
    expect(img.length).toBe(0x2000 + 0x18000);
    expect([img.readUInt32LE(0), img.readUInt32LE(4), img.readUInt32LE(8), img.readUInt32LE(12), img.readUInt32LE(16)]).toEqual([0x57574f44, 1, 1, 0x18000, 16]);
    expect(img.readUInt32LE(20)).toBe(crc32(img.subarray(24, 24 + 16 * 160)));
    expect(img.subarray(0x1000, 0x2000).every(b => b === 0xff)).toBe(true);        // the second copy is erased
    const e = 24;
    expect([img[e], img[e + 1], img[e + 2], img.readUInt32LE(e + 4), img.readUInt32LE(e + 8)]).toEqual([1, 247, 5, 60264, 26080]);
    expect(img.toString("latin1", e + 12, e + 28)).toBe(m.id);
    expect(img.toString("utf8", e + 29, e + 32)).toBe("orb");
    expect(img.subarray(e + 120, e + 152).toString("hex")).toBe(m.sha256);
    expect(img[24 + 160]).toBe(0);                                                  // slot 1 unused
    expect(Buffer.compare(img.subarray(STORE.slotsAt, STORE.slotsAt + bytes.length), bytes)).toBe(0);
    expect(() => storeImage(Array(6).fill({ ...m, bot: "orb", bytes }), 0x80000)).toThrow(/holds 5/);
  });
});

// Two devices with fake brains (one per device and bot) and a registry with the fake trainer.
function house(over: (c: ReturnType<typeof defaults>) => void = () => {}, samples?: PersonalSamples) {
  const dir = tmp(), r = registry(join(dir, "bots"));
  const cfg = defaults(dir);
  cfg.devices = [{ token: KITCHEN, name: "Küche", room: "kitchen" }, { token: KIDS, name: "Kinderzimmer", room: "kids room" }];
  cfg.vad = { ...cfg.vad, endSilenceMs: 300, noSpeechSeconds: 1, maxTurnSeconds: 4 };
  over(cfg);
  const brains: Record<string, FakeBrain & { closed?: number }> = {}, stt = new FakeStt(), tts = new FakeTts(), logs: Record<string, unknown>[] = [];
  const household = new Household({
    cfg, firmware: new Firmware(join(dir, "fw")), log: e => logs.push(e as Record<string, unknown>), mcpUrl: "http://127.0.0.1:9/mcp",
    stt: () => stt, tts: () => tts, voices: () => [], bots: r.reg, samples,
    makeBrain: (_a: AgentConfig, _o: BrainOptions, owner: string): Brain => {
      const b = new FakeBrain() as FakeBrain & { closed?: number };
      b.close = async () => { b.closed = (b.closed ?? 0) + 1; };
      return (brains[owner] = b);
    },
  });
  r.listen(e => household.botEvent(e));
  closers.push(() => household.close());
  const ws: Record<string, FakeWs> = { kueche: new FakeWs(), kinderzimmer: new FakeWs() };
  household.attach(ws.kueche as unknown as WebSocket, KITCHEN);
  household.attach(ws.kinderzimmer as unknown as WebSocket, KIDS);
  const session = (id: string) => household.byId(id)!.session;
  const send = (id: string, m: object) => session(id).onMessage(JSON.stringify(m));
  const lastWant = (id: string) => ws[id].json().filter(m => m.ww).at(-1)?.ww as { models: { id: string; bot: string; wake: string; sig: string }[]; max: number } | undefined;
  const speak = async (id: string) => {
    await sleep(450);                                                       // a new mic stream starts after a gap
    const before = ws[id].states().length;
    for (const f of [...frames(silence(100)), ...frames(talk(600)), ...frames(silence(2000))]) {
      if (ws[id].states().slice(before).some(s => s !== "listening")) break;
      await session(id).onMessage(f); await sleep(4);
    }
    await until(() => ws[id].states().at(-1) === "idle");
  };
  return { ...r, household, brains, ws, send, lastWant, speak, logs, stt };
}

describe("bots: on the devices", () => {
  it("stops the acknowledgement loop and retries a failed manifest on the next hello", async () => {
    const h = house();
    const hello = { t: "hello", board: "cube", ww: { slots: 8, loaded: [] } };
    const count = () => h.ws.kueche.json().filter(m => m.ww).length;
    await h.send("kueche", hello);
    const id = h.lastWant("kueche")!.models[0].id;
    await h.send("kueche", { t: "ww", loaded: [], failed: [{ id, err: "http" }] });
    expect(count()).toBe(1);
    await h.send("kueche", hello);
    expect(count()).toBe(2);
    await h.send("kueche", { t: "ww", loaded: [id], failed: [] });
    expect(count()).toBe(2);
  });

  it("a bot becomes active only once a device loaded its model; its wake word reaches its own conversation", async () => {
    const h = house();
    await h.send("kueche", { t: "hello", fw: "1.0", board: "cube", ww: { slots: 8, loaded: [] } });
    expect(h.lastWant("kueche")!.models.map(m => m.bot)).toEqual([DEFAULT_BOT]);
    h.reg.sync([{ agent: "kira", wake: "Kira" }]);
    await until(() => h.pending.length === 1);
    // Training: the name does nothing yet, there is no fallback.
    await h.send("kueche", { t: "wake", bot: "kira" });
    expect(h.logs.some(l => l.ev === "wake_unknown_bot")).toBe(true);
    h.pending[0].done();
    await until(() => h.lastWant("kueche")!.models.length === 2);
    const kira = h.lastWant("kueche")!.models[1];
    expect(kira).toMatchObject({ bot: "kira", wake: "Kira" });
    // Still not active: the device has not loaded it.
    expect(h.ws.kueche.json().some(m => m.notify?.title === "Kira")).toBe(false);
    // The model is served only to devices meant to hold it, with its signature.
    expect(h.household.wakeModel(KITCHEN, kira.id)?.sig).toBe("ab".repeat(64));
    expect(h.household.wakeModel(KITCHEN, "ffffffffffffffff")).toBeNull();
    const def = h.lastWant("kueche")!.models[0];
    await h.send("kueche", { t: "ww", loaded: [def.id, kira.id], failed: [] });
    expect(h.ws.kueche.json().find(m => m.notify?.title === "Kira")?.notify.body).toBe("Kira ist bereit. Sag „Kira“ zum Starten.");
    expect(h.ws.kinderzimmer.json().some(m => m.notify?.title === "Kira")).toBe(false);   // not loaded there
    // "Kira": the turn goes to the kitchen's conversation with Kira, named Kira.
    await h.send("kueche", { t: "wake", bot: "kira" });
    await h.speak("kueche");
    expect(h.brains["kueche#kira"].inputs).toHaveLength(1);
    expect(h.brains["kueche#kira"].inputs[0].bot).toBe("kira");
    expect(h.brains["kueche#kira"].inputs[0].persona).toMatch(/^\[Voice instructions[^\n]*\]\nYou are Kira,/);
    expect(h.brains.kueche.inputs).toHaveLength(0);
    // A tap or "Okay Nabu": the default bot, as before.
    await h.send("kueche", { t: "wake", bot: DEFAULT_BOT });
    await h.speak("kueche");
    expect(h.brains.kueche.inputs).toHaveLength(1);
    expect(h.brains.kueche.inputs[0].persona).toMatch(/You are Orb,/);
    // Each device has its own conversation per bot.
    expect(h.brains["kinderzimmer#kira"]).toBeUndefined();
  });

  it("a deleted bot is dropped from the devices at once and its conversations end", async () => {
    const h = house();
    await h.send("kueche", { t: "hello", fw: "1.0", board: "cube", ww: { slots: 8, loaded: [] } });
    h.reg.sync([{ agent: "kira", wake: "Kira" }]);
    await until(() => h.pending.length === 1); h.pending[0].done();
    await until(() => h.lastWant("kueche")!.models.length === 2);
    const ids = h.lastWant("kueche")!.models.map(m => m.id);
    await h.send("kueche", { t: "ww", loaded: ids, failed: [] });
    await h.send("kueche", { t: "wake", bot: "kira" });
    await h.speak("kueche");
    expect(h.brains["kueche#kira"].closed).toBeUndefined();
    h.reg.sync([]);
    expect(h.lastWant("kueche")!.models.map(m => m.bot)).toEqual([DEFAULT_BOT]);
    await until(() => h.brains["kueche#kira"].closed === 1);
    await h.send("kueche", { t: "wake", bot: "kira" });                      // a late wake event: the default bot answers
    await h.speak("kueche");
    expect(h.brains["kueche#kira"].inputs).toHaveLength(1);
    expect(h.brains.kueche.inputs).toHaveLength(1);
  });

  it("a renamed bot keeps answering to the old name until the device loaded the new one", async () => {
    const h = house();
    await h.send("kueche", { t: "hello", fw: "1.0", board: "cube" });
    h.reg.sync([{ agent: "kira", wake: "Kira" }]);
    await until(() => h.pending.length === 1); h.pending[0].done();
    await until(() => h.lastWant("kueche")!.models.length === 2);
    await h.send("kueche", { t: "ww", loaded: h.lastWant("kueche")!.models.map(m => m.id), failed: [] });
    h.reg.sync([{ agent: "kira", wake: "Kiara" }]);
    await until(() => h.pending.length === 2);
    await h.send("kueche", { t: "wake", bot: "kira" });
    await h.speak("kueche");
    expect(h.brains["kueche#kira"].inputs[0].persona).toMatch(/You are Kira,/);
    h.pending[1].done();
    await until(() => h.lastWant("kueche")!.models.length === 3);
    expect(h.lastWant("kueche")!.models.map(m => m.wake)).toEqual(["Okay Nabu", "Kira", "Kiara"]);
    await h.send("kueche", { t: "ww", loaded: h.lastWant("kueche")!.models.map(m => m.id), failed: [] });
    expect(h.lastWant("kueche")!.models.map(m => m.wake)).toEqual(["Okay Nabu", "Kiara"]);
    expect(h.ws.kueche.json().find(m => m.notify?.title === "Kiara")?.notify.body).toMatch(/^Kiara ist bereit/);
  });

  it("tells the device's owner when there are more bots than the device can hold, and honours devices[].bots", async () => {
    const h = house(c => { c.devices[1] = { ...c.devices[1], bots: ["dora"] }; });
    await h.send("kueche", { t: "hello", fw: "1.0", board: "orb-mini", ww: { slots: 5, loaded: [] } });
    await h.send("kinderzimmer", { t: "hello", fw: "1.0", board: "orb-mini", ww: { slots: 5, loaded: [] } });
    h.reg.sync(["anna", "bert", "carl", "dora"].map(a => ({ agent: a, wake: a[0].toUpperCase() + a.slice(1) })));
    for (let i = 0; i < 4; i++) { await until(() => h.pending.length === i + 1); h.pending[i].done(); }
    await until(() => h.reg.usable("dora") && h.lastWant("kueche")!.models.length === 3);
    expect(h.lastWant("kueche")).toMatchObject({ max: 3 });
    expect(h.lastWant("kueche")!.models.map(m => m.bot)).toEqual([DEFAULT_BOT, "anna", "bert"]);
    expect(h.ws.kueche.json().filter(m => m.notify?.title === "OpenHomeHub").at(-1)?.notify.body)
      .toBe("Dieses Gerät hält höchstens 3 Wake-Words. Nicht geladen: Carl, Dora. In config.json begrenzt devices[].bots, welche Bots ein Gerät bekommt.");
    expect(h.logs.some(l => l.ev === "wake_limit" && l.dev === "kueche")).toBe(true);
    expect(h.lastWant("kinderzimmer")!.models.map(m => m.bot)).toEqual([DEFAULT_BOT, "dora"]);
    expect(h.household.wakeModel(KIDS, h.reg.get("anna")!.models[0].id)).toBeNull();   // not this device's
    // A wake event for a bot the device may not use goes to the default bot.
    await h.send("kinderzimmer", { t: "ww", loaded: h.lastWant("kinderzimmer")!.models.map(m => m.id), failed: [] });
    await h.send("kinderzimmer", { t: "wake", bot: "anna" });
    await h.speak("kinderzimmer");
    expect(h.brains["kinderzimmer#anna"]).toBeUndefined();
    expect(h.brains.kinderzimmer.inputs).toHaveLength(1);
  });

  it("serves a model over /ww/bin only with a device token, with its signature", async () => {
    const h = house();
    await h.send("kueche", { t: "hello", fw: "1.0", board: "cube" });
    const def = h.lastWant("kueche")!.models[0];
    const cfg = { ...defaults(tmp()), devices: [{ token: KITCHEN, name: "Küche", room: "" }, { token: KIDS, name: "K", room: "" }] };
    const srv = createServer(cfg, h.household, new Firmware(join(tmp(), "fw")), () => {});
    closers.push(() => srv.close());
    await new Promise<void>(r => srv.listen(0, "127.0.0.1", r));
    const base = `http://127.0.0.1:${(srv.address() as AddressInfo).port}/ww/bin?id=`;
    const ok = await fetch(base + def.id, { headers: { authorization: `Bearer ${KITCHEN}` } });
    expect(ok.status).toBe(200);
    expect(ok.headers.get("x-ww-sig")).toBe(def.sig);
    expect(Buffer.from(await ok.arrayBuffer()).equals(readFileSync(join(MODELS_DIR, "okay_nabu.tflite")))).toBe(true);
    expect((await fetch(base + def.id, { headers: { authorization: "Bearer wrong-token-0123456789" } })).status).toBe(401);
    expect((await fetch(base + "0123456789abcdef", { headers: { authorization: `Bearer ${KITCHEN}` } })).status).toBe(404);
    expect((await fetch(base + "../../etc", { headers: { authorization: `Bearer ${KITCHEN}` } })).status).toBe(404);
  });

  it("logs a model the device could not load, without marking it ready", async () => {
    const h = house();
    await h.send("kueche", { t: "hello", fw: "1.0", board: "cube" });
    h.reg.sync([{ agent: "kira", wake: "Kira" }]);
    await until(() => h.pending.length === 1); h.pending[0].done();
    await until(() => h.lastWant("kueche")!.models.length === 2);
    const [def, kira] = h.lastWant("kueche")!.models;
    await h.send("kueche", { t: "ww", loaded: [def.id], failed: [{ id: kira.id, err: "bad_sig" }] });
    expect(h.logs.find(l => l.ev === "wake_model_failed")).toMatchObject({ bot: "kira", err: "bad_sig" });
    expect(h.ws.kueche.json().some(m => m.notify?.title === "Kira")).toBe(false);
  });
});

export type { WakeModel };

describe("bots: personal recordings", () => {
  const pcm = (s: number) => new Uint8Array(Math.round(s * 16000) * 2);

  it("stores clips as 16 kHz WAV per bot and kind, files a near miss followed by a wake as a wake, and prunes", () => {
    let now = Date.parse("2026-12-07T10:00:00Z");
    const s = new PersonalSamples(join(tmp(), "personal"), () => now);
    expect(s.add("kira", "wake", "kueche", pcm(0.2))).toEqual({ error: "bad length" });
    expect(s.add("..", "wake", "kueche", pcm(1))).toEqual({ error: "bad bot" });
    expect(s.add("kira", "loud" as "wake", "kueche", pcm(1))).toEqual({ error: "bad kind" });
    const w = s.add("kira", "wake", "kueche", pcm(2));
    expect("file" in w && readFileSync(w.file).subarray(0, 4).toString()).toBe("RIFF");
    expect(wav(pcm(1)).readUInt32LE(24)).toBe(16000);
    now += 60_000; s.add("kira", "near", "kueche", pcm(1));            // said once in vain ...
    now += 3_000; s.add("kira", "wake", "kueche", pcm(1));             // ... and again: the near miss was the name
    now += 60_000; s.add("kira", "near", "kinderzimmer", pcm(1));      // a sound that was not the name
    expect(s.count("kira")).toEqual({ wake: 3, near: 1, fresh: 4 });
    expect(s.count("kira", new Date(now - 30_000).toISOString()).fresh).toBe(1);
    expect(s.trainingDir("kira")).toBe(s.botDir("kira"));
    expect(s.trainingDir("lena")).toBeNull();
    for (let i = 0; i < CLIP_KEEP + 3; i++) { now += 1000; s.add("lena", "near", "kueche", pcm(0.5)); }
    expect(s.count("lena").near).toBe(CLIP_KEEP);
    s.add("mia", "wake", "kueche", pcm(1)); s.add("mia", "wake", "kueche", pcm(1));   // the same millisecond
    expect(s.count("mia").wake).toBe(2);
    s.drop("kira");
    expect(existsSync(s.botDir("kira"))).toBe(false);
    s.dropAll();
    expect(existsSync(s.dir)).toBe(false);
  });

  it("takes clips only for a bot the device holds, retrains after enough of them, keeps the old model when the new one is worse, and forgets a removed bot's clips", async () => {
    const samples = new PersonalSamples(join(tmp(), "personal"));
    const h = house(c => { c.bots.personalSamples = true; c.bots.personalRetrainAfter = 3; }, samples);
    await h.send("kueche", { t: "hello", fw: "1.0", board: "cube", ww: { slots: 8, loaded: [] } });
    expect(h.ws.kueche.json().filter(m => m.ww).at(-1)!.ww.clips).toBe(true);
    h.reg.sync([{ agent: "kira", wake: "Kira" }]);
    await until(() => h.pending.length === 1);
    h.pending[0].done({ recall: 0.9, faPerHour: 0.3, nearMiss: 0.05 });
    await until(() => h.lastWant("kueche")!.models.length === 2);
    expect(h.household.wakeClip(KITCHEN, "wake", "kira", pcm(1))).toBe(404);          // not loaded on this device yet
    const kira = h.lastWant("kueche")!.models[1];
    await h.send("kueche", { t: "ww", loaded: [h.lastWant("kueche")!.models[0].id, kira.id] });
    expect(h.household.wakeClip("nope", "wake", "kira", pcm(1))).toBe(401);
    expect(h.household.wakeClip(KITCHEN, "wake", DEFAULT_BOT, pcm(1))).toBe(404);     // the shipped model is not ours to train
    expect(h.household.wakeClip(KITCHEN, "wake", "kira", pcm(0.1))).toBe(400);
    expect(h.household.wakeClip(KITCHEN, "wake", "kira", pcm(1))).toBe(204);
    expect(h.household.wakeClip(KITCHEN, "near", "kira", pcm(1))).toBe(204);
    expect(h.pending.length).toBe(1);
    expect(h.household.wakeClip(KITCHEN, "wake", "kira", pcm(1))).toBe(204);         // the third: retrain
    await until(() => h.pending.length === 2);
    expect(h.pending[1].job).toEqual({ agent: "kira", wake: "Kira", lang: "de", retrain: true });
    expect(h.household.wakeClip(KITCHEN, "wake", "kira", pcm(1))).toBe(204);         // queued once only
    h.pending[1].done({ recall: 0.8, faPerHour: 0.3, nearMiss: 0.05 });               // worse: thrown away
    await until(() => h.events.some(e => e.ev === "bot_retrain_kept_old"));
    expect(h.reg.get("kira")!.models.map(m => m.id)).toEqual([kira.id]);
    h.reg.sync([]);
    await until(() => !existsSync(samples.botDir("kira")));
  });

  it("refuses clips when personal samples are off", async () => {
    const h = house();
    await h.send("kueche", { t: "hello", fw: "1.0", board: "cube", ww: { slots: 8, loaded: [] } });
    expect(h.ws.kueche.json().filter(m => m.ww).at(-1)!.ww.clips).toBeUndefined();
    expect(h.household.wakeClip(KITCHEN, "wake", "kira", pcm(1))).toBe(403);
  });
});
