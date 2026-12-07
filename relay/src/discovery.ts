// Finding the bots: which of the owner's OpenCode agents carry the #openhomehub tag (bots.ts).
//
// OpenCode is the source of truth. Its ACP server lists every agent in the session config option of category "mode"
// (value: the agent id, description: the agent's description) and sends config_option_update when an agent file or
// opencode.json changes while it runs (checked with OpenCode 2.4.5: adding, editing and deleting
// ~/.config/opencode/agents/<name>.md and an "agent" entry in opencode.json each sent one). So:
//  - at start, and whenever something changes, a short-lived probe: `opencode acp` with the devices' environment
//    (agent.mcpScope applies, so it sees the same agents a device would), session/new, read the list, delete the
//    session, stop;
//  - while any device's agent runs, its session/new answers and config_option_update notices are used as they come
//    (brain.ts opts.agents);
//  - device agents stop when idle, so a watcher on OpenCode's config folders (agents/, agent/, opencode.json,
//    OPENCODE_CONFIG_DIR, OPENCODE_CONFIG) starts a probe after a change, and a probe runs every hour as a safety net.
// A failed probe changes nothing: bots are never removed because OpenCode could not be asked.
import { spawn } from "node:child_process";
import { existsSync, mkdirSync, watch, type FSWatcher } from "node:fs";
import { homedir } from "node:os";
import { dirname, join } from "node:path";
import { Readable, Writable } from "node:stream";
import * as acp from "@agentclientprotocol/sdk";
import { botsFromSession, type Found } from "./bots.ts";
import type { AgentConfig } from "./config.ts";
import { launchPlan, type ScopeIo } from "./scope.ts";

const PROBE_TIMEOUT_MS = 60_000;

// Asks OpenCode once which agents it has; null when it does not list them.
export async function probeAgents(cfg: AgentConfig, scopeIo?: ScopeIo): Promise<Found[] | null> {
  mkdirSync(cfg.cwd, { recursive: true });
  const plan = await launchPlan({ ...cfg, bot: undefined }, scopeIo);
  const [cmd, ...args] = cfg.command;
  const child = spawn(cmd, args, { cwd: cfg.cwd, env: { ...process.env, ...plan.env }, stdio: ["pipe", "pipe", "ignore"] });
  const failed = new Promise<never>((_, rej) => {
    child.once("error", e => rej(new Error(`cannot start ${cmd}: ${e.message}`)));
    child.once("exit", code => rej(new Error(`${cmd} exited with code ${code}`)));
  });
  failed.catch(() => {});
  const timer = setTimeout(() => child.kill(), PROBE_TIMEOUT_MS);
  try {
    const stream = acp.ndJsonStream(Writable.toWeb(child.stdin!) as WritableStream<Uint8Array>, Readable.toWeb(child.stdout!) as ReadableStream<Uint8Array>);
    const conn = acp.client({ name: "openhomehub-discovery" })
      .onRequest(acp.methods.client.session.requestPermission, () => ({ outcome: { outcome: "cancelled" as const } }))
      .connect(stream);
    const init = await Promise.race([failed, conn.agent.request(acp.methods.agent.initialize, {
      protocolVersion: acp.PROTOCOL_VERSION,
      clientCapabilities: { fs: { readTextFile: false, writeTextFile: false }, terminal: false },
      clientInfo: { name: "openhomehub-relay", version: "1.0" },
    })]);
    const s = await Promise.race([failed, conn.agent.request(acp.methods.agent.session.new, { cwd: cfg.cwd, mcpServers: [] })]);
    const caps = init.agentCapabilities?.sessionCapabilities;
    try {   // the probe's session is not kept in the owner's history
      if (caps?.delete) await conn.agent.request(acp.methods.agent.session.delete, { sessionId: s.sessionId });
      else if (caps?.close) await conn.agent.request(acp.methods.agent.session.close, { sessionId: s.sessionId });
    } catch { /* gone with the process */ }
    conn.close();
    return botsFromSession(s.configOptions, s.modes);
  } finally {
    clearTimeout(timer);
    child.kill();
  }
}

// Where OpenCode reads agents from, for the watcher: its global config folder and the folders the environment names.
export function opencodeConfigPaths(env: NodeJS.ProcessEnv, agentEnv: Record<string, string> = {}): string[] {
  const e = { ...env, ...agentEnv };
  const base = join(e.XDG_CONFIG_HOME || join(homedir(), ".config"), "opencode");
  const out = [base];
  if (e.OPENCODE_CONFIG_DIR) out.push(e.OPENCODE_CONFIG_DIR);
  if (e.OPENCODE_CONFIG) out.push(dirname(e.OPENCODE_CONFIG));
  return [...new Set(out)];
}

export type DiscoveryDeps = {
  probe(): Promise<Found[] | null>;
  onFound(found: Found[]): void;
  log(ev: object): void;
  paths: string[];
  debounceMs?: number;          // a change starts a probe this long after the last change (default 1500)
  intervalMs?: number;          // and one runs this often anyway (default an hour; 0: never)
  watch?: typeof watch;
};

export class BotDiscovery {
  private d: DiscoveryDeps;
  private watchers: FSWatcher[] = [];
  private timer: ReturnType<typeof setTimeout> | null = null;
  private interval: ReturnType<typeof setInterval> | null = null;
  private probing: Promise<void> | null = null;
  private again = false;
  private closed = false;
  constructor(d: DiscoveryDeps) { this.d = d; }

  start() {
    const w = this.d.watch ?? watch;
    for (const p of this.d.paths) {
      if (!existsSync(p)) continue;
      try {
        // Only what can define an agent: agent files and the config files.
        const fsw = w(p, { recursive: true }, (_ev, name) => {
          const f = String(name ?? "");
          if (!f || /(^|\/)(agents?\/.*\.md|opencode\.jsonc?|config\.json)$/.test(f)) this.changed();
        });
        fsw.on("error", () => {});
        this.watchers.push(fsw);
      } catch (e) { this.d.log({ ev: "bot_watch_failed", err: (e as Error).message.slice(0, 120) }); }
    }
    if (this.d.intervalMs !== 0) this.interval = setInterval(() => void this.refresh(), this.d.intervalMs ?? 3_600_000);
    return this.refresh();
  }
  // Something changed on disk: probe once things are quiet.
  changed() {
    if (this.closed) return;
    if (this.timer) clearTimeout(this.timer);
    this.timer = setTimeout(() => { this.timer = null; void this.refresh(); }, this.d.debounceMs ?? 1500);
  }
  // A list from a running device agent (session/new or config_option_update).
  report(found: Found[]) { if (!this.closed) this.d.onFound(found); }

  // One probe at a time; a change during a probe runs one more afterwards.
  refresh(): Promise<void> {
    if (this.probing) { this.again = true; return this.probing; }
    this.probing = (async () => {
      const t0 = Date.now();
      try {
        const found = await this.d.probe();
        if (this.closed) return;
        if (found) { this.d.log({ ev: "bots_probed", bots: found.length, ms: Date.now() - t0 }); this.d.onFound(found); }
        else this.d.log({ ev: "bots_probe_no_list" });
      } catch (e) { this.d.log({ ev: "bots_probe_failed", err: (e as Error).message.slice(0, 160) }); }
    })().finally(() => {
      this.probing = null;
      if (this.again && !this.closed) { this.again = false; void this.refresh(); }
    });
    return this.probing;
  }
  close() {
    this.closed = true;
    if (this.timer) clearTimeout(this.timer);
    if (this.interval) clearInterval(this.interval);
    for (const w of this.watchers) w.close();
  }
}
