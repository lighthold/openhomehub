// Which MCP servers a device's agent gets. agent.mcpScope "device-only" (the default): the relay's device tools
// (openhomehub) and agent.extraMcpServers, none of the servers in the owner's own OpenCode configuration. A device in the
// kitchen or a child's room must not reach the owner's GitHub, cloud accounts, deploy tools or browser, and every agent
// process would start all of those servers again (about 0.9 GB each on the test Mac). "inherit": OpenCode loads the
// owner's servers as well, as before (the orb agent's permissions still deny their tools).
//
// How, when the agent process starts (launchPlan): `opencode debug config` lists OpenCode's config sources (global,
// OPENCODE_CONFIG, the managed and system ones); OPENCODE_CONFIG_CONTENT, the highest-precedence source, gets a disabled
// stub for every server they define (a higher-precedence config replaces a server object of the same name:
// https://opencode.ai/docs/mcp-servers/), and OPENCODE_DISABLE_PROJECT_CONFIG=1 skips opencode.json files above the
// workspace. The owner's files are not changed. Only the server names are used; nothing else from those configs is
// kept or logged.
import { execFile } from "node:child_process";
import type { AgentConfig } from "./config.ts";

export type McpScope = "device-only" | "inherit";
export const DEVICE_SERVER = "openhomehub";

export type LaunchPlan = {
  env: Record<string, string>;                    // agent.env with the scope applied
  disabled?: number;                              // how many of the owner's servers were turned off
  warning?: string;                               // the owner's servers may still load
};

// What launchPlan runs: injectable for tests.
export type ScopeIo = {
  env: NodeJS.ProcessEnv;
  run(cmd: string, args: string[], opts: { cwd: string; env: NodeJS.ProcessEnv }): Promise<string>;
};

export const realIo = (): ScopeIo => ({
  env: process.env,
  run: (cmd, args, opts) => new Promise((res, rej) =>
    execFile(cmd, args, { ...opts, timeout: 20_000, maxBuffer: 16 << 20 }, (e, out) => e ? rej(e) : res(out))),
});

const json = (s: string | undefined): Record<string, unknown> | null => {
  if (!s) return {};
  try { const v = JSON.parse(s); return v && typeof v === "object" && !Array.isArray(v) ? v : null; } catch { return null; }
};

// The MCP server names of every config source in `opencode debug config` output (JSON after any log lines). mcp is
// {servers: {...}} in OpenCode 2, {name: {...}} in older configs.
export function opencodeServerNames(debugOut: string): string[] {
  const start = debugOut.indexOf("[");
  if (start < 0) throw new Error("no config sources in the output");
  const sources = JSON.parse(debugOut.slice(start)) as { info?: { mcp?: Record<string, unknown> } }[];
  const names = new Set<string>();
  for (const s of sources) {
    const m = s?.info?.mcp;
    if (!m || typeof m !== "object") continue;
    const servers = m.servers && typeof m.servers === "object" ? m.servers as Record<string, unknown> : m;
    for (const [k, v] of Object.entries(servers)) if (v && typeof v === "object") names.add(k);
  }
  return [...names];
}

// The tool-name patterns OpenCode gives a server's tools (<server>_<tool>; other characters may become "_").
const toolPatterns = (name: string) => [...new Set([name, name.replace(/[^A-Za-z0-9_]/g, "_")])].map(n => `${n}_*`);

export async function launchPlan(cfg: AgentConfig, io: ScopeIo = realIo()): Promise<LaunchPlan> {
  const env: Record<string, string> = { ...cfg.env };
  const content = json(env.OPENCODE_CONFIG_CONTENT);
  if (!content) return { env, warning: "agent.env OPENCODE_CONFIG_CONTENT is not a JSON object: the agent's MCP servers are left as they are" };
  const extra = cfg.extraMcpServers.map(s => s.name);
  // The orb agent denies every tool but the device tools and the web: the extra servers' tools are asked about instead
  // (agent.allow, or the owner on the device).
  const orb = (content.agents as Record<string, { permissions?: unknown[] }> | undefined)?.orb;
  if (orb && Array.isArray(orb.permissions) && extra.length)
    orb.permissions = [...orb.permissions, ...extra.flatMap(toolPatterns).map(action => ({ action, resource: "*", effect: "ask" }))];
  // A bot's agent is the owner's own, but on a device it may do only what the orb may: OpenCode appends these
  // permissions to the agent's own and the last match wins, so the orb's list decides (no shell, no files).
  if (cfg.bot && orb && Array.isArray(orb.permissions)) {
    const agents = content.agents as Record<string, Record<string, unknown>>;
    agents[cfg.bot] = { ...(agents[cfg.bot] ?? {}), permissions: orb.permissions };
  }
  if (cfg.mcpScope === "inherit") { env.OPENCODE_CONFIG_CONTENT = JSON.stringify(content); return { env }; }

  env.OPENCODE_DISABLE_PROJECT_CONFIG = "1";
  let names: string[];
  try {
    const probeEnv: NodeJS.ProcessEnv = { ...io.env, ...env };
    delete probeEnv.OPENCODE_CONFIG_CONTENT;        // the relay's own servers are not the owner's
    names = opencodeServerNames(await io.run(cfg.command[0], ["debug", "config", "--standalone"], { cwd: cfg.cwd, env: probeEnv }));
  } catch (e) {
    env.OPENCODE_CONFIG_CONTENT = JSON.stringify(content);
    return { env, warning: `cannot list OpenCode's MCP servers (${(e as Error).message.split("\n")[0].slice(0, 200)}): they stay on` };
  }
  const own = names.filter(n => n !== DEVICE_SERVER && !extra.includes(n));
  const mcp = (content.mcp && typeof content.mcp === "object" ? content.mcp : {}) as { servers?: Record<string, unknown> };
  const stubs = Object.fromEntries(own.map(n => [n, { type: "local", command: ["true"], disabled: true }]));
  content.mcp = { ...mcp, servers: { ...stubs, ...(mcp.servers ?? {}) } };
  env.OPENCODE_CONFIG_CONTENT = JSON.stringify(content);
  return { env, disabled: own.length };
}
