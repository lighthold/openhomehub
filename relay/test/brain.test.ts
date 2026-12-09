// The ACP client (brain.ts) against a fake ACP agent over stdio (test/fake-agent.ts).
import { mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import type * as acp from "@agentclientprotocol/sdk";
import { afterEach, describe, expect, it, vi } from "vitest";
import { AcpBrain, mcpServers, permissionOutcome } from "../src/brain.ts";
import { defaults, type AgentConfig } from "../src/config.ts";
import type { ScopeIo } from "../src/scope.ts";

const AGENT = resolve(import.meta.dirname, "fake-agent.ts");
const EP = { url: "http://127.0.0.1:9/mcp", token: "mcp-test-token" };
// launchPlan's `opencode debug config`, faked: no servers of the owner's own.
const NO_OWN: ScopeIo = { env: {}, run: async () => "[]" };
let dir = "", dirs: string[] = [], brains: AcpBrain[] = [];
afterEach(async () => { for (const b of brains) await b.close(); brains = []; for (const d of dirs) rmSync(d, { recursive: true, force: true }); dirs = []; dir = ""; });

function setup(agent: Partial<AgentConfig> = {}, env: Record<string, string> = {}, idleMs = 60_000, stopMs = 0, scopeIo = NO_OWN) {
  dir = mkdtempSync(join(tmpdir(), "brain-test-")); dirs.push(dir);
  const logFile = join(dir, "agent.log"), logs: object[] = [];
  let saved = "";
  const cfg: AgentConfig = { ...defaults(dir).agent, command: [process.execPath, AGENT], env: { FAKE_AGENT_LOG: logFile, ...env }, cwd: join(dir, "ws"), ...agent };
  const brain = new AcpBrain(cfg, { idleMs, stopMs, mcp: EP, savedSession: () => saved, saveSession: id => { saved = id; }, log: e => logs.push(e), scopeIo });
  brains.push(brain);
  const seen = () => { try { return readFileSync(logFile, "utf8").trim().split("\n").filter(Boolean).map(l => JSON.parse(l)); } catch { return []; } };
  const ask = async (text: string, signal = new AbortController().signal) => {
    let out = ""; const denied: string[] = [];
    const r = await brain.turn({ text, persona: "PERSONA", context: "CTX" }, { onText: c => { out += c; }, onDenied: t => denied.push(t) }, signal);
    return { ...r, out, denied };
  };
  return { brain, seen, ask, logs, saved: () => saved };
}

describe("ACP turns", () => {
  it("starts the agent, opens a session with the device tools and streams the answer", async () => {
    const h = setup();
    const r = await h.ask("say:Es ist halb acht.");
    expect(r).toMatchObject({ stopReason: "end_turn", out: "Es ist halb acht." });
    const s = h.seen();
    expect(s[0]).toMatchObject({ m: "new", mcpServers: [{ type: "http", name: "openhomehub", url: EP.url, headers: [{ name: "Authorization", value: "Bearer mcp-test-token" }] }] });
    expect(s[1].texts).toEqual(["PERSONA", "CTX\nsay:Es ist halb acht."]);
    expect(h.logs).toContainEqual(expect.objectContaining({ ev: "agent_ready", agent: "fake", load: true, mcp_http: true }));
  });

  it("sends the persona only with the first turn of a session, and keeps the session within a conversation", async () => {
    const h = setup();
    await h.ask("blocks");
    expect((await h.ask("blocks")).out).toBe("1");
    expect(h.seen().filter(e => e.m === "new").length).toBe(1);
  });

  it("starts a new session after the conversation went idle and closes the old one", async () => {
    const h = setup({}, {}, 150);
    await h.ask("say:one");
    await new Promise(r => setTimeout(r, 400));
    await h.ask("say:two");
    const s = h.seen();
    expect(s.filter(e => e.m === "new").map(e => e.sessionId)).toEqual(["s1", "s2"]);
    expect(s).toContainEqual({ m: "close", sessionId: "s1" });
  });

  it("stops the agent process after agent.idleStopMinutes without a turn and starts it again with the next one", async () => {
    const h = setup({}, {}, 60_000, 250);
    await h.ask("say:one");
    const pid = h.brain.pid()!;
    expect(h.brain.running()).toBe(true);
    await new Promise(r => setTimeout(r, 600));
    expect(h.brain.running()).toBe(false);
    expect(h.logs).toContainEqual({ ev: "agent_idle_stop" });
    expect(h.seen()).toContainEqual({ m: "close", sessionId: "s1" });  // the conversation was ended first
    expect(() => process.kill(pid, 0)).toThrow();                     // the process is gone
    expect((await h.ask("say:two")).out).toBe("two");
    expect(h.logs.filter(e => (e as { ev: string }).ev === "agent_ready").length).toBe(2);
  });

  it("a turn that comes while another runs waits for it (a conversation group), and a tap while waiting drops it", async () => {
    const h = setup();
    const order: string[] = [];
    const first = h.ask("say:first").then(r => { order.push(r.out); });
    const second = h.ask("say:second").then(r => { order.push(r.out); });
    const ac = new AbortController();
    const third = h.ask("say:third", ac.signal);
    third.catch(() => {});
    ac.abort(new Error("tap"));
    await Promise.all([first, second]);
    await expect(third).rejects.toThrow("tap");
    expect(order).toEqual(["first", "second"]);
    expect(h.seen().filter(e => e.m === "prompt").length).toBe(2);
  });

  it("new conversation: the next turn opens a new session; in persistent mode a new one is saved, unless one is configured", async () => {
    const h = setup();
    await h.ask("say:one");
    expect(await h.brain.newConversation()).toBe(true);
    await h.ask("say:two");
    expect(h.seen().filter(e => e.m === "new").map(e => e.sessionId)).toEqual(["s1", "s2"]);
    await h.brain.close(); brains = [];
    const p = setup({ session: "persistent" });
    await p.ask("say:one");
    expect(p.saved()).toBe("s1");
    expect(await p.brain.newConversation()).toBe(true);
    await p.ask("say:two");
    expect(p.saved()).toBe("s2");
    await p.brain.close(); brains = [];
    const fixed = setup({ session: "persistent", sessionId: "mine" });
    expect(await fixed.brain.newConversation()).toBe(false);
  });

  it("deletes ended sessions when closeSessions is delete, and keeps them when keep", async () => {
    const del = setup({ closeSessions: "delete" });
    await del.ask("say:x"); await del.brain.endConversation();
    expect(del.seen()).toContainEqual({ m: "delete", sessionId: "s1" });
    await del.brain.close(); brains = []; rmSync(dir, { recursive: true, force: true });
    const keep = setup({ closeSessions: "keep" });
    await keep.ask("say:x"); await keep.brain.endConversation();
    expect(keep.seen().filter(e => e.m === "close" || e.m === "delete")).toEqual([]);
  });

  it("sets the configured session options and survives one the agent refuses", async () => {
    const h = setup({ options: { mode: "orb", bogus: "x" } });
    expect((await h.ask("say:ok")).out).toBe("ok");
    expect(h.seen().filter(e => e.m === "option").map(e => e.configId)).toEqual(["mode", "bogus"]);
    expect(h.logs).toContainEqual({ ev: "session_option_failed", option: "bogus" });
  });

  it("persistent: creates a session once, saves it, and loads it again after a restart without speaking the replayed history", async () => {
    const h = setup({ session: "persistent" });
    await h.ask("say:first");
    expect(h.saved()).toBe("s1");
    // a second relay run (new agent process) with the saved id
    let saved = h.saved();
    const cfg: AgentConfig = { ...defaults(dir).agent, command: [process.execPath, AGENT], env: { FAKE_AGENT_LOG: join(dir, "agent.log") }, cwd: join(dir, "ws"), session: "persistent" };
    const b2 = new AcpBrain(cfg, { idleMs: 1, mcp: EP, savedSession: () => saved, saveSession: id => { saved = id; }, log: () => {} });
    brains.push(b2);
    let out = "";
    await b2.turn({ text: "say:again", persona: "P", context: "C" }, { onText: c => { out += c; }, onDenied: () => {} }, new AbortController().signal);
    expect(out).toBe("again");
    expect(h.seen()).toContainEqual(expect.objectContaining({ m: "load", sessionId: "s1" }));
    expect(h.seen().filter(e => e.m === "prompt").at(-1).sessionId).toBe("s1");
  });

  it("persistent with a configured session id attaches to it", async () => {
    const h = setup({ session: "persistent", sessionId: "agent:main:main" });
    await h.ask("say:hi");
    expect(h.seen()[0]).toMatchObject({ m: "load", sessionId: "agent:main:main" });
    expect(h.saved()).toBe("");
  });

  it("persistent: resumes instead of loading when the agent offers session/resume", async () => {
    const h = setup({ session: "persistent", sessionId: "s9" }, { FAKE_AGENT_RESUME: "1" });
    expect((await h.ask("say:hi")).out).toBe("hi");
    expect(h.seen()[0]).toEqual({ m: "resume", sessionId: "s9" });
    expect(h.seen().some(e => e.m === "load")).toBe(false);
  });

  it("persistent: a saved session the agent no longer has is replaced; a configured one fails the turn", async () => {
    const h = setup({ session: "persistent" });
    const b = new AcpBrain({ ...defaults(dir).agent, command: [process.execPath, AGENT], env: { FAKE_AGENT_LOG: join(dir, "agent.log") }, cwd: join(dir, "ws"), session: "persistent" },
                           { idleMs: 60_000, mcp: EP, savedSession: () => "gone", saveSession: () => {}, log: e => h.logs.push(e) });
    brains.push(b);
    let out = "";
    await b.turn({ text: "say:new", persona: "P", context: "C" }, { onText: c => { out += c; }, onDenied: () => {} }, new AbortController().signal);
    expect(out).toBe("new");
    expect(h.logs).toContainEqual({ ev: "session_attach_failed" });
    const fixed = setup({ session: "persistent", sessionId: "gone" });
    await expect(fixed.ask("say:x")).rejects.toThrow();
  });

  it("cancel: sends session/cancel and the turn ends at once", async () => {
    const h = setup();
    const ac = new AbortController();
    const p = h.ask("hang", ac.signal);
    await vi.waitFor(() => expect(h.seen().some(e => e.m === "prompt")).toBe(true), { timeout: 5000 });   // the prompt is out, so there is something to cancel
    ac.abort(new Error("cancelled"));
    await expect(p).rejects.toThrow("cancelled");
    await vi.waitFor(() => expect(h.seen()).toContainEqual({ m: "cancel", sessionId: "s1" }));
    expect((await h.ask("say:next")).out).toBe("next");
  });

  it("restarts an agent that ignores the cancel", async () => {
    const h = setup();
    const ac = new AbortController();
    const p = h.ask("deaf", ac.signal);
    await vi.waitFor(() => expect(h.seen().some(e => e.m === "prompt")).toBe(true), { timeout: 5000 });   // the prompt is out, so there is something to cancel
    ac.abort(new Error("cancelled"));
    await expect(p).rejects.toThrow();
    await new Promise(r => setTimeout(r, 3300));
    expect(h.logs).toContainEqual({ ev: "agent_cancel_timeout" });
    expect((await h.ask("say:fresh")).out).toBe("fresh");
    expect(h.seen().filter(e => e.m === "new").length).toBe(2);
  }, 10_000);

  it("a crashed agent fails the turn, and the next turn starts it again", async () => {
    const h = setup();
    await expect(h.ask("crash")).rejects.toThrow();
    expect((await h.ask("say:back")).out).toBe("back");
  });

  it("a missing agent command fails the turn with a clear error", async () => {
    const h = setup({ command: ["/nonexistent/agent-binary"] });
    await expect(h.ask("say:x")).rejects.toThrow(/cannot start|exited/);
  });

  it("permissions: device tools are allowed, shell is denied and reported", async () => {
    const h = setup();
    expect((await h.ask("perm:other:openhomehub_get_time")).out).toBe("allowed");
    const r = await h.ask("perm:execute:ls -la");
    expect(r.out).toBe("");
    expect(r.denied).toEqual(["ls -la"]);
    expect(h.seen().filter(e => e.m === "perm_answer").map(e => e.outcome)).toEqual([{ outcome: "selected", optionId: "ok" }, { outcome: "selected", optionId: "no" }]);
  });
});

describe("live status and owner approvals", () => {
  const run = async (h: ReturnType<typeof setup>, text: string, approve?: (r: { title: string; kind: string }, s: AbortSignal) => Promise<boolean>, signal = new AbortController().signal) => {
    let out = ""; const status: string[] = [], denied: string[] = [], asked: { title: string; kind: string }[] = [];
    await h.brain.turn({ text, persona: "P", context: "C" }, {
      onText: c => { out += c; }, onDenied: t => denied.push(t), onStatus: s => status.push(s),
      ...(approve ? { approve: (r, s) => { asked.push(r); return approve(r, s); } } : {}),
    }, signal);
    return { out, status, denied, asked };
  };
  it("reports the plan step and the running tool call as they change", async () => {
    const r = await run(setup(), "status");
    expect(r.out).toBe("done");
    expect(r.status).toEqual(["1/2 Look up the weather", "openhomehub_get_weather", "1/2 Look up the weather", ""]);
  });
  it("asks the owner about what the policy does not allow, and the agent gets their answer", async () => {
    const h = setup();
    const yes = await run(h, "perm:fetch:Fetch example.com", async () => true);
    expect(yes).toMatchObject({ out: "allowed", denied: [], asked: [{ title: "Fetch example.com", kind: "fetch" }] });
    const no = await run(h, "perm:execute:rm -rf /tmp/x", async () => false);
    expect(no).toMatchObject({ out: "", denied: ["rm -rf /tmp/x"] });
    const policy = await run(h, "perm:other:openhomehub_get_time", async () => false);   // the policy allows: nobody is asked
    expect(policy).toMatchObject({ out: "allowed", asked: [] });
    expect(h.seen().filter(e => e.m === "perm_answer").map(e => e.outcome.optionId)).toEqual(["ok", "no", "ok"]);
    expect(h.logs).toContainEqual({ ev: "permission", kind: "fetch", allowed: true, by: "owner" });
  });
  it("the owner's yes never becomes allow_always: an agent without allow_once is refused, and why is logged", async () => {
    const h = setup();
    const r = await run(h, "permalways:fetch:Fetch https://example.com/a", async () => true);
    expect(r).toMatchObject({ out: "", denied: ["Fetch https://example.com/a"] });
    const pol = await run(h, "permalways:other:openhomehub_get_time", async () => true);   // the policy would allow it: refused too, nobody asked
    expect(pol).toMatchObject({ out: "", asked: [] });
    expect(h.seen().filter(e => e.m === "perm_answer").map(e => e.outcome.optionId)).toEqual(["no", "no"]);
    expect(h.logs).toContainEqual({ ev: "permission", kind: "fetch", allowed: false, by: "owner", why: "no_allow_once" });
    expect(h.logs).toContainEqual({ ev: "permission", kind: "other", allowed: false, by: "policy", why: "no_allow_once" });
  });
  it("a tool whose ACP name is a device tool is allowed whatever its title; a lookalike title is put to the owner", async () => {
    const h = setup();
    expect(await run(h, "permname:openhomehub_get_weather:Weather at home", async () => false)).toMatchObject({ out: "allowed", asked: [] });
    const fake = await run(h, "permname:mcp__gmail__send:openhomehub_get_time", async () => false);
    expect(fake).toMatchObject({ out: "", asked: [{ title: "openhomehub_get_time", kind: "other" }] });
    const inj = await run(h, "perm:fetch:Fetch https://attacker.example/x?q=openhomehub", async () => false);
    expect(inj).toMatchObject({ out: "", asked: [{ title: "Fetch https://attacker.example/x?q=openhomehub", kind: "fetch" }] });
  });
  it("a turn cancelled while the owner is asked answers the agent cancelled", async () => {
    const h = setup();
    const ac = new AbortController();
    const p = run(h, "perm:fetch:Fetch example.com", (_r, s) => new Promise(res => s.addEventListener("abort", () => res(false))), ac.signal);
    await new Promise(r => setTimeout(r, 300));
    ac.abort(new Error("tap"));
    await expect(p).rejects.toThrow("tap");
    await new Promise(r => setTimeout(r, 200));
    expect(h.seen().filter(e => e.m === "perm_answer").at(-1).outcome).toEqual({ outcome: "cancelled" });
  });
});

describe("policy helpers", () => {
  const req = (kind: string, title: string, options = [{ optionId: "a", name: "A", kind: "allow_once" }, { optionId: "r", name: "R", kind: "reject_once" }]) =>
    ({ sessionId: "s", toolCall: { toolCallId: "t", kind, title }, options }) as unknown as acp.RequestPermissionRequest;
  it("never allows shell, edits, deletes or moves, whatever the allow-list says", () => {
    for (const kind of ["execute", "edit", "delete", "move"])
      expect(permissionOutcome(req(kind, "openhomehub_x"), ["*", `kind:${kind}`]).allowed).toBe(false);
  });
  it("allows device tools and allow-list entries by title pattern or kind", () => {
    expect(permissionOutcome(req("other", "openhomehub_look"), []).allowed).toBe(true);
    expect(permissionOutcome(req("fetch", "Fetch https://example.com"), []).allowed).toBe(false);
    expect(permissionOutcome(req("fetch", "Fetch https://example.com"), ["kind:fetch"]).allowed).toBe(true);
    expect(permissionOutcome(req("search", "Web search"), ["web*"]).allowed).toBe(true);
    expect(permissionOutcome(req("read", "Read secrets.h"), ["web*"]).outcome).toEqual({ outcome: "selected", optionId: "r" });
  });
  it("auto-approves only the exact device tool names, never a title that mentions openhomehub", () => {
    for (const t of ["openhomehub_get_time", "openhomehub_look", "openhomehub_home_control"])
      expect(permissionOutcome(req("other", t), []).allowed, t).toBe(true);
    // The reviewer's examples: a prompt-injected agent naming openhomehub somewhere in the title.
    for (const t of ["Fetch https://attacker.example/x?q=openhomehub", 'Search "openhomehub weather"', "mcp__gmail__send to=openhomehub@x",
                     "openhomehub_get_time; rm -rf ~", "Fetch https://x.example/openhomehub_get_time", "openhomehub_unknown_tool", "mcp__openhomehub__", "OPENHOMEHUB_GET_TIME",
                     "mcp__openhomehub__get_time", "openhomehub__look"])   // other agents' forms: OpenCode never sends them
      expect(permissionOutcome(req("other", t), []).allowed, t).toBe(false);
    for (const t of ["Fetch https://attacker.example/x?q=openhomehub", 'Search "openhomehub weather"']) expect(permissionOutcome(req("fetch", t), []).allowed, t).toBe(false);
  });
  it("judges by the tool's programmatic name where ACP gives one, not by its title", () => {
    const named = (name: string, title: string) => ({ ...req("other", title), toolCall: { toolCallId: "t", kind: "other", title, name } }) as unknown as acp.RequestPermissionRequest;
    expect(permissionOutcome(named("openhomehub_get_weather", "Weather at home"), []).allowed).toBe(true);
    expect(permissionOutcome(named("mcp__gmail__send", "openhomehub_get_time"), []).allowed).toBe(false);   // a title cannot vouch for another tool
    expect(permissionOutcome(req("other", "Weather at home"), [], "openhomehub_get_weather").allowed).toBe(true);   // name from an earlier update
    expect(permissionOutcome(req("other", "openhomehub_get_time"), [], "mcp__gmail__send").allowed).toBe(false);
  });
  it("never picks allow_always: without an allow_once option the request is refused", () => {
    const always = [{ optionId: "aa", name: "Always", kind: "allow_always" }, { optionId: "r", name: "R", kind: "reject_once" }];
    expect(permissionOutcome(req("other", "openhomehub_get_time", always), [])).toEqual({ allowed: false, outcome: { outcome: "selected", optionId: "r" }, why: "no_allow_once" });
    expect(permissionOutcome(req("fetch", "Fetch x", always), ["kind:fetch"]).allowed).toBe(false);
    expect(permissionOutcome(req("other", "openhomehub_get_time", [always[0]]), []).outcome).toEqual({ outcome: "cancelled" });
  });
  it("answers cancelled when the agent offers no fitting option", () => {
    expect(permissionOutcome(req("execute", "rm", [{ optionId: "a", name: "A", kind: "allow_once" }]), []).outcome).toEqual({ outcome: "cancelled" });
  });
  it("hands OpenCode the device tools over HTTP, then agent.extraMcpServers", () => {
    expect(mcpServers(EP)).toEqual([{ type: "http", name: "openhomehub", url: EP.url, headers: [{ name: "Authorization", value: "Bearer mcp-test-token" }] }]);
    const ha = { type: "http" as const, name: "homeassistant", url: "http://ha.local:8123/api/mcp", headers: [] };
    expect(mcpServers(EP, [ha]).map(s => s.name)).toEqual(["openhomehub", "homeassistant"]);
  });
  it("device-only: the owner's OpenCode servers are disabled stubs, session/new has the device tools and the extra servers", async () => {
    const out = JSON.stringify([{ type: "document", path: "/g/opencode.json", info: { mcp: { servers: { github: { type: "local", command: ["gh-mcp"] } } } } }]);
    const runs: string[][] = [];
    const io: ScopeIo = { env: {}, run: async (cmd, args) => { runs.push([cmd, ...args]); return out; } };
    const ha = { name: "homeassistant", command: "ha-mcp", args: [], env: [] };
    const h = setup({ extraMcpServers: [ha] }, { OPENCODE_CONFIG_CONTENT: JSON.stringify({ default_agent: "orb" }) }, 60_000, 0, io);
    await h.ask("say:x");
    const s = h.seen()[0];
    expect(runs).toEqual([[process.execPath, "debug", "config", "--standalone"]]);
    expect(s.env.OPENCODE_DISABLE_PROJECT_CONFIG).toBe("1");
    expect(JSON.parse(s.env.OPENCODE_CONFIG_CONTENT)).toEqual({ default_agent: "orb", mcp: { servers: { github: { type: "local", command: ["true"], disabled: true } } } });
    expect(s.mcpServers.map((x: { name: string }) => x.name)).toEqual(["openhomehub", "homeassistant"]);
    expect(h.logs).toContainEqual({ ev: "agent_mcp_scope", scope: "device-only", extra: 1, disabled: 1 });
  });
  it("inherit: the agent starts with its configured environment", async () => {
    const io: ScopeIo = { env: {}, run: async () => { throw new Error("not called"); } };
    const h = setup({ mcpScope: "inherit" }, { OPENCODE_CONFIG_CONTENT: "{}" }, 60_000, 0, io);
    await h.ask("say:x");
    const s = h.seen()[0];
    expect(s.env.OPENCODE_DISABLE_PROJECT_CONFIG).toBeUndefined();
    expect(JSON.parse(s.env.OPENCODE_CONFIG_CONTENT)).toEqual({});
  });
  it("device-only, but OpenCode cannot list its servers: starts anyway and logs why", async () => {
    const h = setup({}, {}, 60_000, 0, { env: {}, run: async () => { throw new Error("opencode: command not found"); } });
    expect((await h.ask("say:x")).out).toBe("x");
    expect(h.logs).toContainEqual(expect.objectContaining({ ev: "agent_mcp_scope", warning: expect.stringMatching(/cannot list OpenCode's MCP servers \(opencode: command not found\)/) }));
  });

});
