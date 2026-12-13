// Several devices at once (household.ts): a kitchen Cube and a kids' room Orb Mini, each with its own token, session,
// agent, state, MCP token and notifications, talking at the same time. With fakes for Hex and the voice; the agent is
// either a fake brain or the fake ACP agent over stdio (one process per device, as in production).
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import type http from "node:http";
import type { AddressInfo } from "node:net";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { Client } from "@modelcontextprotocol/sdk/client/index.js";
import { StreamableHTTPClientTransport } from "@modelcontextprotocol/sdk/client/streamableHttp.js";
import type { WebSocket } from "ws";
import { afterEach, describe, expect, it } from "vitest";
import { WakeArbiter } from "../src/arbiter.ts";
import { AcpBrain, type Brain } from "../src/brain.ts";
import { defaults, type AgentConfig, type Config } from "../src/config.ts";
import { Firmware } from "../src/firmware.ts";
import { Household, type BrainOptions } from "../src/household.ts";
import { startMcp } from "../src/mcp.ts";
import { FakeBrain, FakeStt, FakeTts, FakeWs, sleep } from "./fakes.ts";
import { frames, silence, talk } from "./fixtures.ts";

const KITCHEN = "kitchen-token-0123456789", KIDS = "kids-room-token-0123456789";
const AGENT = resolve(import.meta.dirname, "fake-agent.ts");
let dirs: string[] = [], closers: (() => Promise<unknown> | unknown)[] = [], sockets: FakeWs[] = [];
afterEach(async () => {
  for (const ws of sockets) ws.emit("close");
  for (const c of closers.reverse()) await c();
  for (const d of dirs) rmSync(d, { recursive: true, force: true });
  dirs = []; closers = []; sockets = [];
});

type Opts = { acp?: boolean; over?(c: Config): void; prepare?(dir: string): void; windowMs?: number };
function house(o: Opts = {}) {
  const dir = mkdtempSync(join(tmpdir(), "household-test-")); dirs.push(dir);
  o.prepare?.(dir);
  const cfg = defaults(dir);
  cfg.devices = [{ token: KITCHEN, name: "Küche", room: "kitchen" }, { token: KIDS, name: "Kinderzimmer", room: "kids room" }];
  cfg.vad = { ...cfg.vad, endSilenceMs: 300, noSpeechSeconds: 1, maxTurnSeconds: 4 };
  cfg.timezone = "UTC";
  cfg.agent = { ...cfg.agent, command: [process.execPath, AGENT], cwd: join(dir, "ws"), mcpScope: "inherit" };   // no `opencode debug config` here
  o.over?.(cfg);
  // Swappable per device: the sessions call through to whatever h.stt[id] / h.tts[id] is at the time.
  const stt: Record<string, FakeStt> = { kueche: new FakeStt(), kinderzimmer: new FakeStt() };
  const tts: Record<string, FakeTts> = { kueche: new FakeTts(), kinderzimmer: new FakeTts() }, brains: Record<string, FakeBrain> = {};
  const brainOpts: Record<string, BrainOptions> = {}, logs: Record<string, unknown>[] = [];
  const agentLog = (owner: string) => join(dir, `agent-${owner.replace(":", "-")}.log`);
  const household = new Household({
    cfg, firmware: new Firmware(join(dir, "fw")), log: e => logs.push(e as Record<string, unknown>), mcpUrl: "http://127.0.0.1:9/mcp",
    stt: id => ({ transcribe: (w, sig) => stt[id].transcribe(w, sig), close: async () => {} }),
    tts: id => ({ synth: (t, l) => tts[id].synth(t, l) }),
    arbiter: new WakeArbiter(o.windowMs ?? 1500, e => logs.push(e as Record<string, unknown>)), voices: () => [],
    makeBrain: (agent: AgentConfig, opts: BrainOptions, owner: string): Brain => {
      brainOpts[owner] = opts;
      if (o.acp) return new AcpBrain({ ...agent, env: { FAKE_AGENT_LOG: agentLog(owner) } }, opts);
      return (brains[owner] = new FakeBrain());
    },
  });
  closers.push(() => household.close());
  const ws: Record<string, FakeWs> = {};
  for (const [id, token] of [["kueche", KITCHEN], ["kinderzimmer", KIDS]]) {
    ws[id] = new FakeWs(); sockets.push(ws[id]);
    household.attach(ws[id] as unknown as WebSocket, token);
  }
  const session = (id: string) => household.byId(id)!.session;
  // Streams audio into a device like its firmware: 20 ms frames, mic on until the relay says thinking/speaking/idle.
  const speak = async (id: string, pcm: Uint8Array) => {
    const all = [...frames(silence(100)), ...frames(pcm), ...frames(silence(2000))], before = ws[id].states().length;
    for (const f of all) {
      if (ws[id].states().slice(before).some(s => s !== "listening")) break;
      await session(id).onMessage(f); await sleep(4);
    }
  };
  const until = async (pred: () => boolean, ms = 4000) => { for (const t0 = Date.now(); !pred(); await sleep(5)) if (Date.now() - t0 > ms) throw new Error("timed out"); };
  const seen = (owner: string) => { try { return readFileSync(agentLog(owner), "utf8").trim().split("\n").filter(Boolean).map(l => JSON.parse(l)); } catch { return []; } };
  return { dir, cfg, household, stt, tts, brains, brainOpts, logs, ws, session, speak, until, seen };
}
const idle = (ws: FakeWs) => ws.states().at(-1) === "idle";

describe("household: several devices at once", () => {
  it("two devices ask at the same moment: both are answered in parallel, each by its own agent with its own history", async () => {
    const h = house({ acp: true });
    h.stt.kueche.next = ["slow:400:Das Essen ist um sieben fertig.", "say:Ja, um sieben."];
    h.stt.kinderzimmer.next = ["slow:400:Ein Drache ist ein großes Tier."];
    const t0 = Date.now();
    await Promise.all([h.speak("kueche", talk(600)), h.speak("kinderzimmer", talk(600))]);
    await h.until(() => idle(h.ws.kueche) && idle(h.ws.kinderzimmer));
    const both = Date.now() - t0;
    expect(h.ws.kueche.states()).toEqual(["listening", "thinking", "speaking", "idle"]);
    expect(h.ws.kinderzimmer.states()).toEqual(["listening", "thinking", "speaking", "idle"]);
    expect(h.tts.kueche.calls.map(c => c.text)).toEqual(["Das Essen ist um sieben fertig."]);
    expect(h.tts.kinderzimmer.calls.map(c => c.text)).toEqual(["Ein Drache ist ein großes Tier."]);
    // The two agents' turns overlapped: each 400 ms, together far less than 800 ms after their start.
    const k = h.seen("kueche"), c = h.seen("kinderzimmer");
    const span = (l: { m: string; at: number }[]) => [l.find(e => e.m === "slow_start")!.at, l.find(e => e.m === "slow_end")!.at];
    const [ks, ke] = span(k), [cs, ce] = span(c);
    expect(Math.max(ks, cs)).toBeLessThan(Math.min(ke, ce));         // interleaved
    expect(both).toBeLessThan(4000);
    // Each prompt names its device and room; each agent process has only its own device's conversation.
    expect(k.find(e => e.m === "prompt").texts.at(-1)).toMatch(/From the device "Küche" in the kitchen\.\]\nslow:400:Das Essen/);
    expect(c.find(e => e.m === "prompt").texts.at(-1)).toMatch(/From the device "Kinderzimmer" in the kids room\.\]\nslow:400:Ein Drache/);
    expect(k.find(e => e.m === "prompt").texts[0]).toMatch(/the device "Küche" in the kitchen\. Whoever talks to you is in the kitchen/);
    expect(JSON.stringify(c.filter(e => e.m === "prompt"))).not.toMatch(/um sieben/);
    expect(k.find(e => e.m === "new").mcpServers[0].headers[0].value).toBe(`Bearer ${h.household.mcpToken("kueche")}`);
    expect(c.find(e => e.m === "new").mcpServers[0].headers[0].value).toBe(`Bearer ${h.household.mcpToken("kinderzimmer")}`);
    expect(h.household.mcpToken("kueche")).not.toBe(h.household.mcpToken("kinderzimmer"));
    // A follow-up in the kitchen stays in the kitchen's session.
    await h.speak("kueche", talk(600));
    await h.until(() => h.tts.kueche.calls.length === 2);
    expect(h.seen("kueche").filter(e => e.m === "new").length).toBe(1);
    expect(h.seen("kueche").filter(e => e.m === "prompt").length).toBe(2);
    // Every log line about a device names it.
    const turns = h.logs.filter(l => l.ev === "turn" || l.ev === "agent_ready" || l.ev === "session_open");
    expect(turns.length).toBeGreaterThan(4);
    expect(turns.every(l => l.dev === "kueche" || l.dev === "kinderzimmer")).toBe(true);
  });

  it("keeps each device's state apart: alarms, timer, hello and personal settings", async () => {
    const h = house();
    await h.session("kueche").onMessage(JSON.stringify({ t: "hello", fw: "0.9", board: "cube", cam: true }));
    await h.session("kinderzimmer").onMessage(JSON.stringify({ t: "hello", fw: "0.9", board: "orb-mini" }));
    await h.session("kueche").onMessage(JSON.stringify({ t: "alarms", list: [{ time: "06:30", label: "work" }] }));
    await h.session("kinderzimmer").onMessage(JSON.stringify({ t: "alarms", list: [{ time: "07:15", label: "school" }] }));
    expect((await h.session("kueche").callTool("list_alarms", {})).text).toBe("Alarms: 06:30 work.");
    expect((await h.session("kinderzimmer").callTool("list_alarms", {})).text).toBe("Alarms: 07:15 school.");
    await h.session("kinderzimmer").callTool("personalize", { name: "Nova" });
    expect(h.session("kinderzimmer").me().assistantName).toBe("Nova");
    expect(h.session("kueche").me().assistantName).toBe("Orb");
    await h.household.close(); closers = [];
    const k = JSON.parse(readFileSync(join(h.dir, "devices", "kueche", "state.json"), "utf8"));
    const c = JSON.parse(readFileSync(join(h.dir, "devices", "kinderzimmer", "state.json"), "utf8"));
    expect([k.device.board, k.alarms[0].time, k.personal]).toEqual(["cube", "06:30", undefined]);
    expect([c.device.board, c.alarms[0].time, c.personal.assistantName]).toEqual(["orb-mini", "07:15", "Nova"]);
  });

  it("the same token twice: the live connection keeps its place (4409); another device's token never blocks", async () => {
    const h = house();
    const again = new FakeWs(); sockets.push(again);
    h.household.attach(again as unknown as WebSocket, KITCHEN);
    await h.until(() => again.closed !== null);
    expect(again.closed).toEqual([4409, "token already connected"]);
    expect(again.json()).toEqual([{ busy: { reason: "token_in_use", retry: 30 } }]);
    expect(h.ws.kueche.closed).toBeNull();
    expect(h.ws.kinderzimmer.closed).toBeNull();
    expect(h.household.devices("kueche").map(d => [d.id, d.online, d.self])).toEqual([["kueche", true, true], ["kinderzimmer", true, false]]);
  });

  it("moves the single-device state.json to the first device on the first start", async () => {
    const h = house({ prepare: dir => writeFileSync(join(dir, "state.json"), JSON.stringify({
      device: { fw: "0.9", board: "cube" }, alarms: [{ time: "06:00" }], timerEnds: 0, agentSession: "s-old", mcpToken: "old-mcp-token-0123456789",
      personal: { assistantName: "Nova" } })) });
    expect(existsSync(join(h.dir, "state.json"))).toBe(false);
    expect(existsSync(join(h.dir, "state.json.migrated"))).toBe(true);
    expect(h.household.byId("kueche")!.store.data).toMatchObject({ alarms: [{ time: "06:00" }], agentSession: "s-old", mcpToken: "old-mcp-token-0123456789" });
    expect(h.session("kueche").me().assistantName).toBe("Nova");
    expect(h.household.byId("kinderzimmer")!.store.data.alarms).toEqual([]);
    expect(h.household.route("old-mcp-token-0123456789")).toBe(h.household.byId("kueche")!.host);   // the old token still reaches the device
    expect(h.logs).toContainEqual({ ev: "state_migrated", dev: "kueche" });
    // A second start leaves everything where it is.
    const again = house({ prepare: dir => {
      mkdirSync(join(dir, "devices", "kueche"), { recursive: true });
      writeFileSync(join(dir, "devices", "kueche", "state.json"), JSON.stringify({ alarms: [{ time: "05:00" }] }));
      writeFileSync(join(dir, "state.json"), JSON.stringify({ alarms: [{ time: "06:00" }] }));
    } });
    expect(again.household.byId("kueche")!.store.data.alarms).toEqual([{ time: "05:00" }]);
    expect(existsSync(join(again.dir, "state.json"))).toBe(true);
  });

  it("hands each agent the idle stop time, and a group's agent its own token", () => {
    const h = house({ over: c => { c.agent.idleStopMinutes = 30; } });
    expect(h.brainOpts.kueche.stopMs).toBe(30 * 60_000);
    expect(Object.keys(h.brainOpts).sort()).toEqual(["kinderzimmer", "kueche"]);
  });
});

describe("household: MCP tools bound to the device that asks", () => {
  let mcp: http.Server | null = null;
  afterEach(async () => { if (mcp) await new Promise(r => { mcp!.closeAllConnections(); mcp!.close(r); }); mcp = null; });
  async function tools(h: ReturnType<typeof house>) {
    mcp = await startMcp(h.household.route, 0, () => {});
    const url = `http://127.0.0.1:${(mcp.address() as AddressInfo).port}/mcp`;
    return async (id: string) => {
      const c = new Client({ name: "test", version: "1" });
      await c.connect(new StreamableHTTPClientTransport(new URL(url), { requestInit: { headers: { Authorization: `Bearer ${h.household.mcpToken(id)}` } } }));
      closers.push(() => c.close());
      return c;
    };
  }
  const text = (r: unknown) => ((r as { content: { text: string }[] }).content.at(-1)!.text);

  it("each device's token reaches only that device's tools", async () => {
    const h = house(), client = await tools(h);
    const kitchen = await client("kueche"), kids = await client("kinderzimmer");
    await kitchen.callTool({ name: "set_timer", arguments: { minutes: 12 } });
    expect(h.ws.kueche.json()).toContainEqual({ timer: { op: "set", secs: 720 } });
    expect(h.ws.kinderzimmer.json().filter(m => m.timer)).toEqual([]);
    expect(text(await kids.callTool({ name: "check_timer", arguments: {} }))).toBe("No timer is running.");
    await h.session("kueche").onMessage(JSON.stringify({ t: "timer", left: 720 }));
    expect(text(await kitchen.callTool({ name: "check_timer", arguments: {} }))).toMatch(/^1[12] minutes/);
    expect((await kids.listTools()).tools.map(t => t.name)).toEqual(expect.arrayContaining(["list_devices", "announce"]));
    expect(text(await kids.callTool({ name: "list_devices", arguments: {} }))).toBe("Küche (kitchen): connected\nKinderzimmer (kids room): connected, this device");
  });

  it("announce speaks on the named room or device, never on the one that asked, and is a notification there", async () => {
    const h = house(), client = await tools(h), kitchen = await client("kueche");
    expect(text(await kitchen.callTool({ name: "announce", arguments: { target: "dem Kinderzimmer", text: "Das Essen ist fertig." } }))).toBe("Sent to Kinderzimmer.");
    await h.until(() => h.tts.kinderzimmer.calls.length === 1);
    expect(h.tts.kinderzimmer.calls[0].text).toBe("Küche. Das Essen ist fertig.");
    expect(h.ws.kinderzimmer.json()).toContainEqual(expect.objectContaining({ notify: expect.objectContaining({ title: "Küche", body: "Das Essen ist fertig.", prio: "high" }) }));
    expect(h.ws.kinderzimmer.json().some(m => m.approve)).toBe(false);
    expect(h.ws.kueche.json().some(m => m.notify)).toBe(false);
    expect(text(await kitchen.callTool({ name: "announce", arguments: { target: "kids room", text: "Zähne putzen." } }))).toBe("Sent to Kinderzimmer.");
    expect(text(await kitchen.callTool({ name: "announce", arguments: { target: "all", text: "Gute Nacht." } }))).toBe("Sent to Kinderzimmer.");
    await h.until(() => h.tts.kinderzimmer.calls.length === 3);        // read out one after another
    expect(text(await kitchen.callTool({ name: "announce", arguments: { target: "Küche", text: "Hallo." } }))).toMatch(/talking through/);
    expect(text(await kitchen.callTool({ name: "announce", arguments: { target: "Garage", text: "Hallo." } }))).toMatch(/No other device matches/);
    // An offline device gets the card when it is back, but no stale speech.
    h.ws.kinderzimmer.emit("close");
    const spoken = h.tts.kinderzimmer.calls.length;
    expect(text(await kitchen.callTool({ name: "announce", arguments: { target: "Kinderzimmer", text: "Später." } }))).toMatch(/Not connected, shown later as a card: Kinderzimmer/);
    const back = new FakeWs(); sockets.push(back);
    h.household.attach(back as unknown as WebSocket, KIDS);
    await h.session("kinderzimmer").onMessage(JSON.stringify({ t: "hello", fw: "0.9", board: "orb-mini" }));
    await sleep(50);
    expect(back.json().some(m => m.notify?.body === "Später.")).toBe(true);
    expect(h.tts.kinderzimmer.calls.length).toBe(spoken);
  });

  it("with one device the household tools are not offered", async () => {
    const h = house({ over: c => { c.devices = [c.devices[0]]; } }), client = await tools(h);
    const names = (await (await client("kueche")).listTools()).tools.map(t => t.name);
    expect(names).not.toContain("announce");
    expect(names).not.toContain("list_devices");
  });
});

describe("household: one question heard by two devices", () => {
  it("the same question on two devices: only the one that heard it louder answers, the other goes idle silently", async () => {
    const h = house();
    for (const id of ["kueche", "kinderzimmer"]) h.stt[id].text = "Wie spät ist es?";
    await Promise.all([h.speak("kueche", talk(700, -12)), h.speak("kinderzimmer", talk(700, -30))]);
    await h.until(() => idle(h.ws.kueche) && idle(h.ws.kinderzimmer));
    expect(h.brains.kueche.inputs.length).toBe(1);
    expect(h.brains.kinderzimmer.inputs.length).toBe(0);
    expect(h.ws.kinderzimmer.states()).toEqual(["listening", "thinking", "idle"]);
    expect(h.tts.kinderzimmer.calls).toEqual([]);
    expect(h.logs).toContainEqual(expect.objectContaining({ ev: "duplicate_wake", dropped: "kinderzimmer", kept: "kueche" }));
    expect(h.logs).toContainEqual(expect.objectContaining({ ev: "turn", dev: "kinderzimmer", result: "duplicate" }));
  });

  it("two people asking different things at the same moment are both answered", async () => {
    const h = house();
    h.stt.kueche.text = "Wann ist das Essen fertig?"; h.stt.kinderzimmer.text = "Spiel ein Lied über Drachen.";
    await Promise.all([h.speak("kueche", talk(700, -12)), h.speak("kinderzimmer", talk(700, -30))]);
    await h.until(() => idle(h.ws.kueche) && idle(h.ws.kinderzimmer));
    expect(h.brains.kueche.inputs.map(i => i.text)).toEqual(["Wann ist das Essen fertig?"]);
    expect(h.brains.kinderzimmer.inputs.map(i => i.text)).toEqual(["Spiel ein Lied über Drachen."]);
    expect(h.logs.some(l => l.ev === "duplicate_wake")).toBe(false);
  });
});

describe("household: conversations", () => {
  it("\"neues Gespräch\" starts a fresh conversation for that device only", async () => {
    const h = house();
    h.stt.kueche.text = "Neues Gespräch.";
    await h.speak("kueche", talk(600));
    await h.until(() => idle(h.ws.kueche));
    expect(h.brains.kueche.newConversations).toBe(1);
    expect(h.brains.kinderzimmer.newConversations).toBe(0);
    expect(h.brains.kueche.inputs).toEqual([]);                        // the agent never saw it
    expect(h.tts.kueche.calls.map(c => c.text)).toEqual(["Okay, wir fangen neu an."]);
  });

  it("devices of one conversationGroup share one agent: turns take turns, and the tools act on the device whose turn runs", async () => {
    const h = house({ over: c => { c.devices = c.devices.map(d => ({ ...d, conversationGroup: "wohnbereich" })); } });
    expect(Object.keys(h.brains)).toEqual(["group:wohnbereich"]);
    const shared = h.brains["group:wohnbereich"], token = h.brainOpts["group:wohnbereich"].mcp.token;
    expect(token).not.toBe(h.household.mcpToken("kueche"));
    let running = 0, most = 0;
    shared.script = async (input, hooks) => {
      running++; most = Math.max(most, running);
      await h.household.route(token)!.call("set_volume", { change: "up" });   // the group's token: this turn's device
      await sleep(150);
      hooks.onText(input.text.includes("Küche") ? "Hier ist die Küche." : "Hier ist das Wohnzimmer.");
      running--;
      return { stopReason: "end_turn" };
    };
    // A real shared AcpBrain runs one turn after another; the fake does the same through this queue.
    let tail = Promise.resolve();
    const turn = shared.turn.bind(shared);
    shared.turn = (i, hk, s) => { const run = tail.then(() => turn(i, hk, s)); tail = run.then(() => {}, () => {}); return run; };
    h.stt.kueche.text = "Was ist in der Küche?"; h.stt.kinderzimmer.text = "Und hier?";
    await Promise.all([h.speak("kueche", talk(600)), h.speak("kinderzimmer", talk(600))]);
    await h.until(() => idle(h.ws.kueche) && idle(h.ws.kinderzimmer));
    expect(most).toBe(1);
    expect(h.ws.kueche.json().filter(m => m.volume).length).toBe(1);
    expect(h.ws.kinderzimmer.json().filter(m => m.volume).length).toBe(1);
    expect(shared.inputs.map(i => i.context)).toEqual(expect.arrayContaining([expect.stringMatching(/"Küche"/), expect.stringMatching(/"Kinderzimmer"/)]));
    expect(shared.inputs.every(i => !/Whoever talks to you/.test(i.persona))).toBe(true);   // the persona names no single device
  });

  it("a paired device joins while the relay runs, a device paired again gets its new token, an unpaired one leaves", async () => {
    const h = house();
    const office = { token: "office-token-0123456789", name: "Büro", room: "office", id: "buero", conversationGroup: "", sessionId: "", bots: null };
    h.household.add(office);
    expect(h.household.byToken("office-token-0123456789")?.dev.id).toBe("buero");
    const ws = new FakeWs(); sockets.push(ws);
    h.household.attach(ws as unknown as WebSocket, "office-token-0123456789");
    expect(h.household.byId("buero")!.session.online()).toBe(true);
    h.household.add({ ...office, token: "office-token-new-0123456789" });            // paired again: same member, new token
    expect(h.household.members.filter(m => m.dev.id === "buero")).toHaveLength(1);
    expect(ws.closed?.[0]).toBe(4401);
    expect(h.household.byToken("office-token-0123456789")).toBeNull();
    expect(await h.household.remove("buero")).toBe(true);
    expect(h.household.byToken("office-token-new-0123456789")).toBeNull();
    expect(h.household.members.map(m => m.dev.id)).toEqual(["kueche", "kinderzimmer"]);
    expect(await h.household.remove("buero")).toBe(false);
  });
});
