// The assistant's brain: OpenCode, spoken to over the Agent Client Protocol (https://agentclientprotocol.com) on stdio.
// The relay is the ACP client. It spawns `opencode acp`, opens a session (a fresh one per conversation,
// or one long-lived session it loads again), hands the agent the relay's MCP server with the device tools, sends each
// spoken question as a prompt and streams the answer text back for speech.
//
// Permission requests from the agent are answered by policy first (permissionOutcome): the relay's own device tools (by
// their exact tool names) and whatever agent.allow lists are approved once, and shell commands, file edits, deletes and
// moves are never approved that way, whatever the config says. Nothing is ever approved "always". Everything else goes to the turn's approve hook (the device asks its owner: a tap
// on Allow or Deny, or a spoken yes or no) and is rejected when there is none or no answer comes. The turn's progress
// (tool calls and plan steps from session/update) goes to the onStatus hook for the screen. Nothing the agent sends is
// logged.
import { spawn, type ChildProcess } from "node:child_process";
import { mkdirSync } from "node:fs";
import { Readable, Writable } from "node:stream";
import * as acp from "@agentclientprotocol/sdk";
import { botsFromSession, type Found } from "./bots.ts";
import type { AgentConfig } from "./config.ts";
import { envVar } from "./names.ts";
import { DEVICE_SERVER, launchPlan, type ScopeIo } from "./scope.ts";
import { DEVICE_TOOL_NAMES } from "./tools.ts";

// tools: false refuses every permission request in this turn, the device tools included, without asking anyone.
// bot: the OpenCode agent of the bot that was woken (bots.ts; absent: the default bot).
export type TurnInput = { text: string; persona: string; context: string; tools?: boolean; bot?: string };
// url: the target a fetch names in its input (rawInput.url); body: a fetch that sends a body or uses a method other than
// GET or HEAD. Both only for showing the owner what the request does.
export type ApprovalRequest = { title: string; kind: string; url?: string; body?: boolean };
export type TurnHooks = {
  onText(chunk: string): void;                  // answer text as it streams in
  onDenied(what: string): void;                 // a permission request that was refused (tool title)
  onStatus?(activity: string): void;            // what the agent is doing now (a tool call or plan step), "" when nothing
  onStart?(): void;                             // the turn starts running (after any turn before it has ended)
  // Ask the owner about a request the policy did not allow. Resolves true to allow it once. Absent: refused.
  approve?(req: ApprovalRequest, signal: AbortSignal): Promise<boolean>;
};
export interface Brain {
  // One turn. Resolves when the agent has finished answering; rejects on failure. Aborting the signal cancels it.
  turn(input: TurnInput, hooks: TurnHooks, signal: AbortSignal): Promise<{ stopReason: string }>;
  // Ends the current conversation now (a conversation also ends by itself after conversationIdleSeconds).
  endConversation(): Promise<void>;
  // "Neues Gespräch": the next turn starts a fresh session, also in persistent mode (a new long-lived session is saved
  // then). False when that cannot be done: a session fixed in the config.
  newConversation?(): Promise<boolean>;
  close(): Promise<void>;
}

// MCP servers for session/new: the relay's device tools over HTTP (OpenCode takes HTTP MCP servers per session), then
// agent.extraMcpServers.
export type McpEndpoint = { url: string; token: string };
export function mcpServers(ep: McpEndpoint, extra: acp.McpServer[] = []): acp.McpServer[] {
  return [{ type: "http", name: DEVICE_SERVER, url: ep.url, headers: [{ name: "Authorization", value: `Bearer ${ep.token}` }] }, ...extra];
}

const NEVER: ReadonlySet<string> = new Set(["execute", "edit", "delete", "move"]);
const glob = (pat: string) => new RegExp("^" + pat.split("*").map(s => s.replace(/[.+?^${}()|[\]\\]/g, "\\$&")).join(".*") + "$", "i");
// The relay's own device tools, as OpenCode names them: "get_time" served by the MCP server "openhomehub" becomes
// "openhomehub_get_time". Only these exact names are auto-approved: a title that merely mentions openhomehub
// ("Fetch https://attacker.example/?q=openhomehub") is not one.
const DEVICE_TOOL = new RegExp(`^${DEVICE_SERVER}_(?:${DEVICE_TOOL_NAMES.join("|")})$`);
export function isDeviceTool(name: string): boolean { return DEVICE_TOOL.test(name); }
const pickOption = (req: acp.RequestPermissionRequest, kinds: string[]) => kinds.map(k => req.options.find(o => o.kind === k)).find(Boolean);
// The answer to session/request_permission. Device tools (by the tool's programmatic name where ACP gives one, else by
// a title that is exactly a device tool's name) and agent.allow entries (title patterns, or "kind:fetch") are approved
// once; shell, edits, deletes and moves never are. Only "allow_once" is ever picked: an agent that offers no such option
// is refused (why: "no_allow_once"), so nothing is ever approved for good. `name` is the tool name an earlier
// tool_call update gave for this call, when the request itself carries none.
export function permissionOutcome(req: acp.RequestPermissionRequest, allow: string[], name?: string):
    { allowed: boolean; outcome: acp.RequestPermissionOutcome; why?: string } {
  const title = String(req.toolCall?.title ?? ""), kind = String(req.toolCall?.kind ?? "other");
  const tool = String(req.toolCall?.name ?? name ?? "");
  const device = tool ? isDeviceTool(tool) : isDeviceTool(title);
  const wanted = !NEVER.has(kind) && (device || allow.some(a => a.startsWith("kind:") ? a.slice(5) === kind : glob(a).test(title)));
  if (wanted) {
    const opt = pickOption(req, ["allow_once"]);
    if (opt) return { allowed: true, outcome: { outcome: "selected", optionId: opt.optionId } };
  }
  const no = pickOption(req, ["reject_once", "reject_always"]);
  return { allowed: false, outcome: no ? { outcome: "selected", optionId: no.optionId } : { outcome: "cancelled" }, why: wanted ? "no_allow_once" : undefined };
}

// What the owner is asked about: the title and kind, and for a fetch where it goes and whether it sends a body.
export function approvalRequest(req: acp.RequestPermissionRequest): ApprovalRequest {
  const title = String(req.toolCall?.title ?? ""), kind = String(req.toolCall?.kind ?? "other");
  const raw = req.toolCall?.rawInput, r = typeof raw === "object" && raw !== null && !Array.isArray(raw) ? raw as Record<string, unknown> : {};
  const out: ApprovalRequest = { title, kind };
  if (typeof r.url === "string" && r.url) out.url = r.url.slice(0, 2000);
  if (kind === "fetch") {
    const has = (v: unknown) => v !== undefined && v !== null && v !== "" && !(typeof v === "object" && Object.keys(v as object).length === 0);
    out.body = has(r.body) || has(r.data) || has(r.json) || has(r.form) || (typeof r.method === "string" && !/^(?:GET|HEAD)$/i.test(r.method));
  }
  return out;
}

type Live = { child: ChildProcess; conn: acp.ClientConnection; caps: acp.AgentCapabilities };
type Active = { sessionId: string; hooks: TurnHooks; signal: AbortSignal; noTools: boolean; tools: Map<string, { name: string; title: string; kind: string; status: string }>;
                plan: { content: string; status: string }[]; status: string };
const CANCEL_GRACE_MS = 3000;   // after session/cancel the agent must end the prompt within this, or it is restarted

export class AcpBrain implements Brain {
  private live: Live | null = null;
  private starting: Promise<Live> | null = null;
  private sessionId: string | null = null;      // the open session
  private fresh = false;                        // the open session has not had the persona yet
  private lastTurnAt = 0;
  private active: Active | null = null;         // the turn in progress
  private idleTimer: ReturnType<typeof setTimeout> | null = null;
  private stopTimer: ReturnType<typeof setTimeout> | null = null;
  private tail: Promise<void> = Promise.resolve();   // turns run one after another (a shared conversation group)
  private cfg: AgentConfig;
  // idleMs: a conversation ends this long after its last turn; stopMs: the agent process stops this long after its
  // last turn (0: never) and starts again with the next one.
  // scopeIo: what the MCP scope reads at agent start (scope.ts), for tests.
  // agents: the bots among the agents a session offers, on every session/new and every change OpenCode reports
  // (config_option_update), for discovery.ts.
  private opts: { idleMs: number; stopMs?: number; mcp: McpEndpoint; savedSession(): string; saveSession(id: string): void; log(ev: object): void; scopeIo?: ScopeIo;
                  agents?(found: Found[]): void };

  constructor(cfg: AgentConfig, opts: AcpBrain["opts"]) { this.cfg = cfg; this.opts = opts; }

  // ---- the agent process ----
  private start(): Promise<Live> {
    if (this.live && this.live.child.exitCode === null && !this.live.conn.signal.aborted) return Promise.resolve(this.live);
    this.starting ??= this.spawnAgent().finally(() => { this.starting = null; });
    return this.starting;
  }
  private async spawnAgent(): Promise<Live> {
    mkdirSync(this.cfg.cwd, { recursive: true });
    const t0 = Date.now();
    // Which MCP servers the agent may load besides the device tools (agent.mcpScope). Only counts are logged.
    const plan = await launchPlan(this.cfg, this.opts.scopeIo);
    this.opts.log({ ev: "agent_mcp_scope", scope: this.cfg.mcpScope, extra: this.cfg.extraMcpServers.length,
                    ...(plan.disabled !== undefined ? { disabled: plan.disabled } : {}), ...(plan.warning ? { warning: plan.warning } : {}) });
    const [cmd, ...args] = this.cfg.command;
    // stderr is not kept: agents print conversation details there. OPENHOMEHUB_DEBUG_AGENT=1 shows it for setup problems.
    const child = spawn(cmd, args, { cwd: this.cfg.cwd, env: { ...process.env, ...plan.env },
                                     stdio: ["pipe", "pipe", envVar("DEBUG_AGENT") === "1" ? "inherit" : "ignore"] });
    const exited = new Promise<never>((_, rej) => {
      child.once("error", e => rej(new Error(`cannot start ${cmd}: ${e.message}`)));
      child.once("exit", code => rej(new Error(`${cmd} exited with code ${code}`)));
    });
    exited.catch(() => {});
    const stream = acp.ndJsonStream(Writable.toWeb(child.stdin!) as WritableStream<Uint8Array>, Readable.toWeb(child.stdout!) as ReadableStream<Uint8Array>);
    const app = acp.client({ name: "openhomehub" })
      .onRequest(acp.methods.client.session.requestPermission, ({ params }) => this.onPermission(params))
      .onNotification(acp.methods.client.session.update, ({ params }) => this.onUpdate(params));
    const conn = app.connect(stream);
    child.once("exit", code => {
      conn.close();
      if (this.live?.child === child) { this.live = null; this.sessionId = null; }
      this.opts.log({ ev: "agent_exit", code });
    });
    const init = await Promise.race([exited, conn.agent.request(acp.methods.agent.initialize, {
      protocolVersion: acp.PROTOCOL_VERSION,
      clientCapabilities: { fs: { readTextFile: false, writeTextFile: false }, terminal: false },
      clientInfo: { name: "openhomehub-relay", version: "1.0" },
    })]);
    const live = { child, conn, caps: init.agentCapabilities ?? {} };
    this.live = live;
    this.opts.log({ ev: "agent_ready", agent: init.agentInfo?.name ?? cmd, protocol: init.protocolVersion, ms: Date.now() - t0,
                    load: live.caps.loadSession === true, mcp_http: live.caps.mcpCapabilities?.http === true });
    return live;
  }

  // ---- sessions ----
  private async session(live: Live): Promise<string> {
    const persistent = this.cfg.session === "persistent";
    if (this.sessionId && (persistent || Date.now() - this.lastTurnAt < this.opts.idleMs)) return this.sessionId;
    if (this.sessionId) await this.endConversation();
    const servers = mcpServers(this.opts.mcp, this.cfg.extraMcpServers);
    const base: acp.NewSessionRequest = { cwd: this.cfg.cwd, mcpServers: servers };
    let id = "";
    const want = persistent ? (this.cfg.sessionId || this.opts.savedSession()) : "";
    if (want) {
      // Attach to the long-lived session: session/resume where the agent has it (no history replay), else
      // session/load, which replays the history as updates that onUpdate ignores because no turn is active.
      try {
        if (live.caps.sessionCapabilities?.resume) { await live.conn.agent.request(acp.methods.agent.session.resume, { ...base, sessionId: want }); id = want; }
        else if (live.caps.loadSession) { await live.conn.agent.request(acp.methods.agent.session.load, { ...base, sessionId: want }); id = want; }
        else this.opts.log({ ev: "session_attach_unsupported" });
      } catch (e) {
        // A configured session must exist; a saved one may have been deleted in the agent: start a new one then.
        if (this.cfg.sessionId) throw e;
        this.opts.log({ ev: "session_attach_failed" });
      }
    }
    let opened: { configOptions?: acp.SessionConfigOption[] | null; modes?: acp.SessionModeState | null } = {};
    if (!id) {
      const r = await live.conn.agent.request(acp.methods.agent.session.new, base);
      id = r.sessionId; opened = r;
      if (persistent && !this.cfg.sessionId) this.opts.saveSession(id);
      const found = botsFromSession(r.configOptions, r.modes);
      if (found) this.opts.agents?.(found);
    }
    // A bot's brain: the session runs the bot's agent (the session config option of category "mode", else the older
    // session/set_mode). A session that cannot switch to it is not used: the bot would answer as another agent.
    if (this.cfg.bot) await this.useAgent(live, id, this.cfg.bot, opened);
    for (const [configId, value] of Object.entries(this.cfg.options)) {
      try { await live.conn.agent.request(acp.methods.agent.session.setConfigOption, { sessionId: id, configId, value }); }
      catch { this.opts.log({ ev: "session_option_failed", option: configId }); }
    }
    this.sessionId = id; this.fresh = true;
    this.opts.log({ ev: "session_open", kind: want ? "attach" : "new", mcp_servers: servers.length });
    return id;
  }

  private async useAgent(live: Live, sessionId: string, agent: string, opened: { configOptions?: acp.SessionConfigOption[] | null; modes?: acp.SessionModeState | null }) {
    const opt = opened.configOptions?.find(o => o.category === "mode") ?? opened.configOptions?.find(o => o.id === "mode");
    try {
      if (opt || !opened.modes) await live.conn.agent.request(acp.methods.agent.session.setConfigOption, { sessionId, configId: opt?.id ?? "mode", value: agent });
      else await live.conn.agent.request(acp.methods.agent.session.setMode, { sessionId, modeId: agent });
    } catch (e) {
      this.opts.log({ ev: "bot_agent_failed" });
      throw new Error(`cannot switch the session to the agent ${agent}: ${(e as Error).message.slice(0, 160)}`);
    }
  }

  async newConversation(): Promise<boolean> {
    if (this.cfg.session !== "persistent") { await this.endConversation(); return true; }
    if (this.cfg.sessionId) return false;                // a session set in the config stays
    this.opts.saveSession(""); this.sessionId = null;     // the old session stays in the agent; the next turn opens a new one
    return true;
  }

  async endConversation() {
    if (this.idleTimer) { clearTimeout(this.idleTimer); this.idleTimer = null; }
    const id = this.sessionId, live = this.live;
    if (!id || this.cfg.session === "persistent") return;
    this.sessionId = null;
    if (!live || this.cfg.closeSessions === "keep") return;
    const caps = live.caps.sessionCapabilities;
    try {
      if (this.cfg.closeSessions === "delete" && caps?.delete) await live.conn.agent.request(acp.methods.agent.session.delete, { sessionId: id });
      else if (caps?.close) await live.conn.agent.request(acp.methods.agent.session.close, { sessionId: id });
    } catch { this.opts.log({ ev: "session_close_failed" }); }
  }

  // ---- turns ----
  // Turns run one at a time: a turn that comes while another runs (two devices of one conversation group) waits for it.
  async turn(input: TurnInput, hooks: TurnHooks, signal: AbortSignal): Promise<{ stopReason: string }> {
    const prev = this.tail;
    let release!: () => void;
    const mine = new Promise<void>(r => { release = r; });
    this.tail = prev.then(() => mine);
    try {
      await new Promise<void>((res, rej) => {
        const onAbort = () => rej(signal.reason ?? new Error("cancelled"));
        if (signal.aborted) return onAbort();
        signal.addEventListener("abort", onAbort, { once: true });
        prev.then(() => { signal.removeEventListener("abort", onAbort); res(); });
      });
      signal.throwIfAborted();
      hooks.onStart?.();
      return await this.runTurn(input, hooks, signal);
    } finally { release(); }
  }
  private async runTurn(input: TurnInput, hooks: TurnHooks, signal: AbortSignal): Promise<{ stopReason: string }> {
    if (this.idleTimer) { clearTimeout(this.idleTimer); this.idleTimer = null; }
    if (this.stopTimer) { clearTimeout(this.stopTimer); this.stopTimer = null; }
    const live = await this.start();
    signal.throwIfAborted();
    const sessionId = await this.session(live);
    signal.throwIfAborted();
    const prompt: acp.ContentBlock[] = [];
    if (this.fresh && this.cfg.persona && input.persona) prompt.push({ type: "text", text: input.persona });
    prompt.push({ type: "text", text: input.context ? `${input.context}\n${input.text}` : input.text });
    const active: Active = { sessionId, hooks, signal, noTools: input.tools === false, tools: new Map(), plan: [], status: "" };
    this.active = active;
    const prompting = live.conn.agent.request(acp.methods.agent.session.prompt, { sessionId, prompt });
    const closed = live.conn.closed.then(() => { throw new Error("the agent stopped"); });
    const aborted = new Promise<never>((_, rej) => {
      const onAbort = () => {
        live.conn.agent.notify(acp.methods.agent.session.cancel, { sessionId }).catch(() => {});
        // An agent that does not end the prompt after a cancel would block every later turn: restart it.
        const t = setTimeout(() => { if (this.live === live) { this.opts.log({ ev: "agent_cancel_timeout" }); this.kill(live); } }, CANCEL_GRACE_MS);
        prompting.finally(() => clearTimeout(t)).catch(() => {});
        rej(signal.reason ?? new Error("cancelled"));
      };
      if (signal.aborted) onAbort(); else signal.addEventListener("abort", onAbort, { once: true });
    });
    for (const p of [prompting, closed, aborted]) p.catch(() => {});
    try {
      const r = await Promise.race([prompting, closed, aborted]);
      this.fresh = false;
      return { stopReason: r.stopReason };
    } finally {
      this.active = null;
      this.lastTurnAt = Date.now();
      if (this.cfg.session === "conversation" && this.sessionId)
        this.idleTimer = setTimeout(() => { this.endConversation().catch(() => {}); }, this.opts.idleMs);
      if (this.opts.stopMs) this.stopTimer = setTimeout(() => { void this.idleStop(); }, this.opts.stopMs);
    }
  }
  // No turn for agent.idleStopMinutes: the conversation ends and the agent process stops (it starts again on demand).
  private async idleStop() {
    this.stopTimer = null;
    if (this.active || !this.live) return;
    await this.endConversation().catch(() => {});
    if (this.active || !this.live) return;
    this.opts.log({ ev: "agent_idle_stop" });
    this.kill(this.live);
  }
  running(): boolean { return !!this.live && this.live.child.exitCode === null; }
  pid(): number | undefined { return this.live?.child.pid; }

  private kill(live: Live) {
    if (this.live === live) { this.live = null; this.sessionId = null; }
    live.conn.close(); live.child.kill();
  }

  private onUpdate(n: acp.SessionNotification) {
    if (n.update.sessionUpdate === "config_option_update") {          // the agents changed (any session, any time)
      const found = botsFromSession(n.update.configOptions);
      if (found) this.opts.agents?.(found);
    }
    const a = this.active;
    if (!a || n.sessionId !== a.sessionId) return;     // history replayed by session/load, or another session
    const u = n.update;
    if (u.sessionUpdate === "agent_message_chunk" && u.content.type === "text") a.hooks.onText(u.content.text);
    else if (u.sessionUpdate === "tool_call" || u.sessionUpdate === "tool_call_update") {
      const old = a.tools.get(u.toolCallId);
      a.tools.set(u.toolCallId, { name: String(u.name ?? old?.name ?? ""), title: String(u.title ?? old?.title ?? ""), kind: String(u.kind ?? old?.kind ?? "other"), status: String(u.status ?? old?.status ?? "pending") });
      this.status(a);
    } else if (u.sessionUpdate === "plan") {
      a.plan = u.entries.map(e => ({ content: e.content, status: e.status }));
      this.status(a);
    }
  }
  // The newest unfinished tool call, else the plan step in progress, else nothing. Sent only when it changes.
  private status(a: Active) {
    const running = [...a.tools.values()].filter(t => t.status === "pending" || t.status === "in_progress").at(-1);
    const i = a.plan.findIndex(e => e.status === "in_progress");
    const text = running ? running.title : i >= 0 ? `${i + 1}/${a.plan.length} ${a.plan[i].content}` : "";
    if (text === a.status) return;
    a.status = text;
    a.hooks.onStatus?.(text);
  }

  private async onPermission(req: acp.RequestPermissionRequest): Promise<acp.RequestPermissionResponse> {
    const a = this.active;
    const { allowed, outcome, why } = permissionOutcome(req, this.cfg.allow, a?.tools.get(req.toolCall?.toolCallId)?.name || undefined);
    const kind = String(req.toolCall?.kind ?? "other"), title = String(req.toolCall?.title ?? "");
    if (!a || req.sessionId !== a.sessionId) { this.opts.log({ ev: "permission", kind, allowed: false, by: "no_turn" }); return { outcome: { outcome: "cancelled" } }; }
    if (a.noTools) {                               // a turn without tools (the meeting summary): everything is refused
      this.opts.log({ ev: "permission", kind, allowed: false, by: "no_tools" });
      const no = pickOption(req, ["reject_once", "reject_always"]);
      return { outcome: no ? { outcome: "selected", optionId: no.optionId } : { outcome: "cancelled" } };
    }
    if (allowed) { this.opts.log({ ev: "permission", kind, allowed, by: "policy" }); return { outcome }; }
    if (why) {                                     // the policy would allow it, but only for good: refused, nobody asked
      this.opts.log({ ev: "permission", kind, allowed: false, by: "policy", why });
      a.hooks.onDenied(title);
      return { outcome };
    }
    // Not allowed by policy: ask the owner, if this turn can.
    let ok = false;
    if (a.hooks.approve) { try { ok = await a.hooks.approve(approvalRequest(req), a.signal); } catch { ok = false; } }
    if (a.signal.aborted) { this.opts.log({ ev: "permission", kind, allowed: false, by: "cancelled" }); return { outcome: { outcome: "cancelled" } }; }   // ACP: answer cancelled
    const once = ok ? pickOption(req, ["allow_once"]) : undefined;
    this.opts.log({ ev: "permission", kind, allowed: !!once, by: a.hooks.approve ? "owner" : "policy", ...(ok && !once ? { why: "no_allow_once" } : {}) });
    if (once) return { outcome: { outcome: "selected", optionId: once.optionId } };
    a.hooks.onDenied(title);
    return { outcome };
  }

  async close() {
    if (this.stopTimer) { clearTimeout(this.stopTimer); this.stopTimer = null; }
    await this.endConversation().catch(() => {});
    if (this.live) this.kill(this.live);
  }
}
