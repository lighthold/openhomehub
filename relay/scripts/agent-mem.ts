// Memory of one agent process (`opencode acp`) as the relay starts it for a device, with its children (the MCP servers
// it starts), in agent.mcpScope "inherit" and "device-only": started, initialised, one session opened, no question.
//   node scripts/agent-mem.ts [seconds to wait, default 15]
// Prints JSON: per scope the total, the process count and each process (program name and MB only: command lines can
// carry tokens). Uses a temporary working directory; nothing is installed.
import { spawn, spawnSync } from "node:child_process";
import { mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { Readable, Writable } from "node:stream";
import * as acp from "@agentclientprotocol/sdk";
import { defaults, resolveAgent } from "../src/config.ts";
import { launchPlan, type McpScope } from "../src/scope.ts";

const wait = Number(process.argv[2] || 15) * 1000;
const dir = mkdtempSync(join(tmpdir(), "openhomehub-agent-mem-"));
type Proc = { pid: number; ppid: number; mb: number; cmd: string };
const ps = (): Proc[] => spawnSync("ps", ["-A", "-o", "pid=,ppid=,rss=,comm="], { encoding: "utf8" }).stdout.trim().split("\n")
  .map(l => l.trim().match(/^(\d+)\s+(\d+)\s+(\d+)\s+(.*)$/)).filter(m => m !== null)
  .map(m => ({ pid: +m[1], ppid: +m[2], mb: Math.round(+m[3] / 1024), cmd: m[4].split("/").pop()!.split(" ")[0] }));

async function measure(scope: McpScope) {
  const cfg = resolveAgent({ ...defaults(dir).agent, mcpScope: scope, cwd: dir });
  const plan = await launchPlan(cfg);
  const [cmd, ...args] = cfg.command;
  const child = spawn(cmd, args, { cwd: dir, env: { ...process.env, ...plan.env }, stdio: ["pipe", "pipe", "ignore"] });
  const conn = acp.client({ name: "agent-mem" }).connect(acp.ndJsonStream(Writable.toWeb(child.stdin!) as WritableStream<Uint8Array>, Readable.toWeb(child.stdout!) as ReadableStream<Uint8Array>));
  try {
    await conn.agent.request(acp.methods.agent.initialize, { protocolVersion: acp.PROTOCOL_VERSION, clientCapabilities: { fs: { readTextFile: false, writeTextFile: false }, terminal: false } });
    await conn.agent.request(acp.methods.agent.session.new, { cwd: dir, mcpServers: [] });
    await new Promise(r => setTimeout(r, wait));
    const procs = ps();
    const tree = (pid: number): Proc[] => procs.filter(p => p.ppid === pid).flatMap(p => [p, ...tree(p.pid)]);
    const all = [procs.find(p => p.pid === child.pid), ...tree(child.pid!)].filter((p): p is Proc => !!p);
    for (const p of all) try { process.kill(p.pid); } catch { /* gone */ }
    return { scope, disabled: plan.disabled, warning: plan.warning, total_mb: all.reduce((n, p) => n + p.mb, 0),
             processes: all.length, each: all.map(p => `${p.cmd} ${p.mb} MB`) };
  } finally { conn.close(); child.kill(); }
}

console.log(JSON.stringify({ inherit: await measure("inherit"), device_only: await measure("device-only") }, null, 1));
rmSync(dir, { recursive: true, force: true });
process.exit(0);
