// Two devices at once with the real speech helpers on this Mac: how much does one device's question slow down when a
// second device speaks at the same moment? Measures Hex (speech to text) and the speech helper (speechd, text to
// speech) with one helper and with a pool of two, and the memory each helper takes. Optionally the memory of one more
// agent process (one per device), as the relay starts it (agent.mcpScope device-only): `node scripts/speech-bench.ts [rounds] [--agent]`.
// Needs Hex with the stt.model of the defaults (cohere_transcribe_2) in /Applications and swiftc; uses temporary files only. Prints JSON.
import { execSync, spawn, spawnSync } from "node:child_process";
import { mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { Readable, Writable } from "node:stream";
import * as acp from "@agentclientprotocol/sdk";
import { defaults, resolveAgent } from "../src/config.ts";
import { wavPcm, wav } from "../src/logic.ts";
import { launchPlan } from "../src/scope.ts";
import { SttPool, type HexTranscriber } from "../src/stt.ts";
import { AutoTts, buildSpeechd } from "../src/tts.ts";

const rounds = Number(process.argv[2]) || 20;
const agentArg = process.argv.indexOf("--agent");
const dir = mkdtempSync(join(tmpdir(), "openhomehub-bench-"));
const cfg = defaults(dir);
const sleep = (ms: number) => new Promise(r => setTimeout(r, ms));
const med = (v: number[]) => { const s = [...v].sort((a, b) => a - b); return Math.round(s[s.length >> 1]); };
const timed = async (p: () => Promise<unknown>) => { const t = performance.now(); await p(); return performance.now() - t; };
// Resident memory of a process and its children, in MB.
const rss = (pid: number | undefined): number => {
  if (!pid) return 0;
  const kids = spawnSync("pgrep", ["-P", String(pid)], { encoding: "utf8" }).stdout.trim().split("\n").filter(Boolean).map(Number);
  const own = Number(execSync(`ps -o rss= -p ${pid}`).toString().trim() || 0) / 1024;
  return Math.round(own + kids.reduce((n, k) => n + rss(k), 0));
};
const question = (text: string, voice: string) => {
  const f = join(dir, `${voice}.wav`);
  spawnSync("say", ["-v", voice, "-o", f, "--file-format=WAVE", "--data-format=LEI16@16000", text]);
  return wav(wavPcm(readFileSync(f)).pcm, 16000);
};
const a = question("Wie wird das Wetter morgen, und brauche ich einen Schirm?", "Anna");
const b = question("What time is it in Tokyo right now?", "Samantha");

// One device alone, then the same request while a second device's request runs: the first device's latency.
async function pair(alone: () => Promise<unknown>, first: () => Promise<unknown>, second: () => Promise<unknown>) {
  const one: number[] = [], two: number[] = [];
  for (let i = 0; i < rounds; i++) {
    one.push(await timed(alone)); await sleep(30);
    const [x, y] = await Promise.all([timed(first), timed(second)]); two.push(Math.max(x, y)); await sleep(30);
  }
  return { alone_ms: med(one), both_slower_ms: med(two), added: `${Math.round((med(two) / med(one) - 1) * 100)} %` };
}

const out: Record<string, unknown> = { rounds, machine: execSync("sysctl -n machdep.cpu.brand_string").toString().trim() };
for (const size of [1, 2]) {
  const pool = SttPool.hex(cfg.stt, size);
  await pool.start();
  for (let i = 0; i < 3; i++) await Promise.all([pool.transcribe("kitchen", a), pool.transcribe("kids", b)]);
  out[`stt_${size}_helper${size > 1 ? "s" : ""}`] = {
    ...(await pair(() => pool.transcribe("kitchen", a), () => pool.transcribe("kitchen", a), () => pool.transcribe("kids", b))),
    rss_mb_each: pool.lanes.workers.map(h => rss((h as HexTranscriber).pid())),
  };
  await pool.close();
}
const bin = await buildSpeechd(join(dir, "bin"));
if (!bin) out.tts = "speechd could not be built (swiftc missing)";
else for (const size of [1, 2]) {
  const settings = () => ({ voices: cfg.tts.voices, rate: 0 });
  const tts = new AutoTts(settings, () => {});
  if (!await tts.useSpeechd([bin], size)) { out.tts = "speechd did not start"; break; }
  const kitchen = tts.forDevice("kitchen", settings), kids = tts.forDevice("kids", settings);
  const s1 = "Morgen wird es bewölkt, mit zwölf Grad am Nachmittag.", s2 = "In Tokyo it is twenty past eleven at night.";
  out[`tts_${size}_helper${size > 1 ? "s" : ""}`] = {
    ...(await pair(() => kitchen.synth(s1, "de"), () => kitchen.synth(s1, "de"), () => kids.synth(s2, "en"))),
    rss_mb_each: tts.helpers().map(h => rss(h.pid())),
  };
  tts.close();
}
if (agentArg > 0) {
  // One more agent process, as each device gets: started and initialised with a session, no question asked (no model call).
  const agent = resolveAgent({ ...cfg.agent, cwd: dir });
  const [cmd, ...args] = agent.command;
  const child = spawn(cmd, args, { cwd: dir, env: { ...process.env, ...(await launchPlan(agent)).env }, stdio: ["pipe", "pipe", "ignore"] });
  const conn = acp.client({ name: "bench" }).connect(acp.ndJsonStream(Writable.toWeb(child.stdin!) as WritableStream<Uint8Array>, Readable.toWeb(child.stdout!) as ReadableStream<Uint8Array>));
  const t0 = Date.now();
  await conn.agent.request(acp.methods.agent.initialize, { protocolVersion: acp.PROTOCOL_VERSION, clientCapabilities: { fs: { readTextFile: false, writeTextFile: false }, terminal: false } });
  await conn.agent.request(acp.methods.agent.session.new, { cwd: dir, mcpServers: [] });
  const ready = Date.now() - t0;
  await sleep(3000);
  const procs = spawnSync("ps", ["-A", "-o", "pid=,ppid=,rss=,comm="], { encoding: "utf8" }).stdout.trim().split("\n").map(l => l.trim().split(/\s+/));
  const tree = (pid: number): string[][] => procs.filter(p => Number(p[1]) === pid).flatMap(p => [p, ...tree(Number(p[0]))]);
  out.agent = { start_ms: ready, rss_mb: rss(child.pid),
                processes: [procs.find(p => Number(p[0]) === child.pid), ...tree(child.pid!)].filter(Boolean).map(p => `${p![3].split("/").pop()} ${Math.round(Number(p![2]) / 1024)} MB`) };
  conn.close(); child.kill();
}
console.log(JSON.stringify(out, null, 1));
rmSync(dir, { recursive: true, force: true });
process.exit(0);
