// Makes the project's release signing key pair: what .github/workflows/release.yml signs each board's app image with
// (the OTA_PROJECT_KEY secret), and what the relay (relay/src/projectkey.ts) and the installer's generic images
// (firmware/openhomehub/ota_project_pubkey.h) check release images against.
//   node tools/make_project_key.mjs [--out <file>] [--write-pubkey]
// The private key is written as PKCS#8 PEM, the same format as the owner's OTA key (relay/src/otasign.ts), to --out
// (default ~/.config/openhomehub/ota-project.key), mode 600; an existing file is never overwritten. The script prints
// the public key (hex) and the file's path, never the private key. --write-pubkey also writes the public key into the
// two committed files above. Store the file's content as the repository secret OTA_PROJECT_KEY
// (`gh secret set OTA_PROJECT_KEY < <file>`), keep the file offline, and commit the two public key files.
import { createPublicKey, generateKeyPairSync } from "node:crypto";
import { chmodSync, existsSync, mkdirSync, writeFileSync } from "node:fs";
import { homedir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { parseArgs } from "node:util";

const { values } = parseArgs({ options: { out: { type: "string" }, "write-pubkey": { type: "boolean" }, help: { type: "boolean", short: "h" } } });
if (values.help) { process.stdout.write("usage: node tools/make_project_key.mjs [--out <file>] [--write-pubkey]\n"); process.exit(0); }
const file = resolve(values.out ?? join(homedir(), ".config", "openhomehub", "ota-project.key"));
if (existsSync(file)) { process.stderr.write(`${file} exists: not overwritten\n`); process.exit(1); }

const { privateKey } = generateKeyPairSync("ed25519");
mkdirSync(dirname(file), { recursive: true, mode: 0o700 });
writeFileSync(file, privateKey.export({ type: "pkcs8", format: "pem" }), { mode: 0o600, flag: "wx" });
chmodSync(file, 0o600);
const der = createPublicKey(privateKey).export({ type: "spki", format: "der" });
const pub = der.subarray(der.length - 32), hex = pub.toString("hex");

if (values["write-pubkey"]) {
  const root = resolve(import.meta.dirname, "..");
  const relay = join(root, "relay/src/projectkey.ts"), header = join(root, "firmware/openhomehub/ota_project_pubkey.h");
  const { readFileSync } = await import("node:fs");
  const ts = readFileSync(relay, "utf8").replace(/export const PROJECT_OTA_PUBKEY = "[0-9a-f]*";/, `export const PROJECT_OTA_PUBKEY = "${hex}";`);
  writeFileSync(relay, ts);
  const bytes = [...pub].map(b => "0x" + b.toString(16).padStart(2, "0"));
  const h = readFileSync(header, "utf8").replace(/static const unsigned char OTA_PROJECT_PUBKEY\[32\] = \{[^}]*\};/,
    `static const unsigned char OTA_PROJECT_PUBKEY[32] = {\n  ${bytes.slice(0, 16).join(", ")},\n  ${bytes.slice(16).join(", ")}\n};`);
  writeFileSync(header, h);
  process.stdout.write(`wrote the public key into ${relay} and ${header}\n`);
}
process.stdout.write(`public key: ${hex}\nprivate key: ${file} (mode 600; set it as the OTA_PROJECT_KEY secret, then keep it offline)\n`);
