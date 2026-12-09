// Release updates for the devices (src/updates.ts): shows what waits for your agreement, and installs it.
//   npm run update                 the release images the relay verified and keeps for you (per board)
//   npm run update -- --check      looks at the latest release now (at most every 10 minutes)
//   npm run update -- --install    agrees: the relay offers them to the devices, which install when idle
// Run it on the relay's Mac while the relay runs; it asks over 127.0.0.1 with the control token (server.ts POST
// /update), like npm run pair.
import { readFileSync } from "node:fs";
import { join } from "node:path";
import { parseArgs } from "node:util";
import { loadConfig } from "../src/config.ts";
import { CONTROL_TOKEN_FILE } from "../src/pairing.ts";

const fail = (m: string): never => { process.stderr.write(m + "\n"); process.exit(1); };
const { values } = parseArgs({ options: { check: { type: "boolean" }, install: { type: "boolean" }, help: { type: "boolean", short: "h" } } });
if (values.help) { process.stdout.write("usage: npm run update [-- --check | --install]\n"); process.exit(0); }

let cfg;
try { cfg = loadConfig(); } catch (e) { fail((e as Error).message); }
const host = cfg!.host === "0.0.0.0" || cfg!.host === "::" ? "127.0.0.1" : cfg!.host;
let control = "";
try { control = readFileSync(join(cfg!.dataDir, CONTROL_TOKEN_FILE), "utf8").trim(); }
catch { fail("the relay is not running (no control token in its data folder): start it first"); }

let res: Response;
try {
  res = await fetch(`http://${host.includes(":") ? `[${host}]` : host}:${cfg!.port}/update`, {
    method: "POST", headers: { authorization: `Bearer ${control}`, "content-type": "application/json" },
    body: JSON.stringify({ check: !!values.check, install: !!values.install }), signal: AbortSignal.timeout(180_000) });
} catch (e) { fail(`cannot reach the relay on port ${cfg!.port}: ${(e as Error).message}`); }
const out = await res!.json().catch(() => ({})) as { ok?: boolean; message?: string; waiting?: { board: string; version: string }[]; installed?: { board: string; version: string }[] };
if (!out.ok) fail(String(out.message ?? `the relay answered ${res!.status}`));
const list = (xs: { board: string; version: string }[]) => xs.map(x => `${x.board} ${x.version}`).join(", ");
if (out.installed) process.stdout.write(out.installed.length ? `offered to the devices: ${list(out.installed)} (they install when idle)\n` : "nothing waits to be installed\n");
else if (out.waiting?.length) process.stdout.write(`waiting for you: ${list(out.waiting)}. Install: npm run update -- --install\n`);
else process.stdout.write("no update waits\n");
