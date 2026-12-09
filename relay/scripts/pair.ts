// Pairs a device with the running relay, or unpairs one. Run it on the relay's Mac as the user the relay runs as.
//   npm run pair -- <code> --name <name> [--room <room>]   the six digits the device shows; name and room as in config.json
//   npm run pair -- --unpair <id>                           removes a device (its id: the name in lower case, or "id")
// The relay must be running. The script reads the control token the relay wrote at start (<data dir>/control.token,
// mode 600) and the public half of your OTA signing key (~/.config/openhomehub/ota-signing.key, OPENHOMEHUB_OTA_KEY;
// created here on first use, like build.sh does), and asks the relay over 127.0.0.1 (server.ts POST /pair). The relay
// sends the device its token, the relay's identity key and that OTA key; from then on the device takes firmware images
// only when they are signed with your key (firmware/openhomehub/ota_push.sh signs them). The private key never leaves
// this Mac and is never printed.
import { readFileSync } from "node:fs";
import { join } from "node:path";
import { parseArgs } from "node:util";
import { loadConfig } from "../src/config.ts";
import { loadKey, OTA_KEY_FILE, publicKeyRaw } from "../src/otasign.ts";
import { CONTROL_TOKEN_FILE } from "../src/pairing.ts";

const fail = (m: string): never => { process.stderr.write(m + "\n"); process.exit(1); };
const { values, positionals } = parseArgs({ allowPositionals: true, options: {
  name: { type: "string" }, room: { type: "string", default: "" }, unpair: { type: "string" }, help: { type: "boolean", short: "h" } } });
if (values.help || (!values.unpair && positionals.length !== 1)) {
  process.stdout.write("usage: npm run pair -- <code> --name <name> [--room <room>] | npm run pair -- --unpair <id>\n");
  process.exit(values.help ? 0 : 1);
}

let cfg;
try { cfg = loadConfig(); } catch (e) { fail((e as Error).message); }
const host = cfg!.host === "0.0.0.0" || cfg!.host === "::" ? "127.0.0.1" : cfg!.host;
let control = "";
try { control = readFileSync(join(cfg!.dataDir, CONTROL_TOKEN_FILE), "utf8").trim(); }
catch { fail("the relay is not running (no control token in its data folder): start it first"); }

async function ask(path: string, body: object): Promise<{ status: number; out: Record<string, unknown> }> {
  let res: Response;
  try {
    res = await fetch(`http://${host.includes(":") ? `[${host}]` : host}:${cfg!.port}${path}`, {
      method: "POST", headers: { authorization: `Bearer ${control}`, "content-type": "application/json" }, body: JSON.stringify(body),
      signal: AbortSignal.timeout(30_000) });
  } catch (e) { return fail(`cannot reach the relay on port ${cfg!.port}: ${(e as Error).message}`); }
  const text = await res.text();
  let out: Record<string, unknown> = {};
  try { out = JSON.parse(text); } catch { out = { message: text }; }
  return { status: res.status, out };
}

if (values.unpair) {
  const { status, out } = await ask("/unpair", { id: values.unpair });
  if (status !== 200) fail(`not unpaired: ${String(out.message ?? status)}`);
  process.stdout.write(`unpaired ${values.unpair}: its token no longer works (the device shows a new code after "forget pairing")\n`);
} else {
  const code = positionals[0].replace(/\s+/g, "");
  if (!/^\d{6}$/.test(code)) fail("the code is the six digits the device shows");
  if (!values.name) fail("give the device a name: --name Kitchen (and --room kitchen)");
  const file = OTA_KEY_FILE();
  const { key, created } = loadKey(file, true);
  if (created) process.stderr.write(`created your OTA signing key: ${file} (keep it; your devices take only images signed with it)\n`);
  const ota = Buffer.from(publicKeyRaw(key)).toString("hex");
  const { status, out } = await ask("/pair", { code, name: values.name, room: values.room, ota });
  if (status !== 200) fail(`not paired: ${String(out.message ?? status)}`);
  process.stdout.write(`paired: ${String(out.name)} (${String(out.board)}), id ${String(out.id)}${out.replaced ? ", paired again with a new token" : ""}. It connects in a few seconds.\n`);
  // The device shows its own address under the code: another one here means a device that read the code off the screen
  // paired in its place (only the code wins a run, SECURITY.md).
  process.stdout.write(`It connected from ${String(out.address)}: the device showed the same address under its code. If not, run npm run pair -- --unpair ${String(out.id)} now.\n`);
}
