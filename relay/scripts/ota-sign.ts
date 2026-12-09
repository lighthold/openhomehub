// The owner's OTA signing key (relay/src/otasign.ts has the scheme).
//   node relay/scripts/ota-sign.ts header <out.h>                 writes ota_pubkey.h; creates the key on first use
//   node relay/scripts/ota-sign.ts sign <image.bin> <board> <ver> prints the image's signature (128 hex digits)
//   node relay/scripts/ota-sign.ts sign --legacy <image.bin> ...  the same in the form firmware 0.7 and older checks
//   node relay/scripts/ota-sign.ts pubkey                         prints the public key (hex)
//   node relay/scripts/ota-sign.ts release-sign <image.bin> <board> <ver>
//                                                                 the same as sign, for release.yml with the project key:
//                                                                 refuses a key that is not the one in src/projectkey.ts
//   node relay/scripts/ota-sign.ts wake-image <out.bin> <size>    the wake-word store with the default bot's model
//                                                                 ("Okay Nabu") for a model partition of <size> bytes
// header also writes WAKE_PUBKEY, from the relay's wake-model key (OPENHOMEHUB_WAKE_KEY or
// ~/.config/openhomehub/wake-signing.key, created on first use; relay/src/wakeword.ts).
// OPENHOMEHUB_OTA_KEY: another key file than ~/.config/openhomehub/ota-signing.key. The private key is never printed.
import { readFileSync, renameSync, writeFileSync } from "node:fs";
import { mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { DEFAULT_BOT } from "../src/bots.ts";
import { loadKey, OTA_KEY_FILE, pubkeyHeader, publicKeyRaw, signImage } from "../src/otasign.ts";
import { PROJECT_OTA_PUBKEY } from "../src/projectkey.ts";
import { defaultModel, storeImage, WAKE_KEY_FILE } from "../src/wakeword.ts";

const [cmd, ...args] = process.argv.slice(2);
const file = OTA_KEY_FILE();
const fail = (m: string): never => { process.stderr.write(m + "\n"); process.exit(1); };
try {
  if (cmd === "header" && args.length === 1) {
    const { key, created } = loadKey(file, true);
    if (created) process.stderr.write(`created a new OTA signing key: ${file} (keep it; devices built with it take only images it signs)\n`);
    const wake = loadKey(WAKE_KEY_FILE(), true);
    if (wake.created) process.stderr.write(`created the wake-model key: ${WAKE_KEY_FILE()} (the relay signs wake-word models with it)\n`);
    writeFileSync(args[0] + ".tmp", pubkeyHeader(publicKeyRaw(key), publicKeyRaw(wake.key)), { mode: 0o644 });
    renameSync(args[0] + ".tmp", args[0]);
  } else if (cmd === "sign" && (args.length === 3 || (args.length === 4 && args[0] === "--legacy"))) {
    const [bin, board, version] = args.slice(-3);
    process.stdout.write(signImage(loadKey(file, false).key, board, version, readFileSync(bin), args.length === 4 ? "legacy" : "current") + "\n");
  } else if (cmd === "release-sign" && args.length === 3) {
    const key = loadKey(file, false).key, pub = Buffer.from(publicKeyRaw(key)).toString("hex");
    if (!PROJECT_OTA_PUBKEY) fail("relay/src/projectkey.ts has no project key yet: commit the public key (tools/make_project_key.mjs --write-pubkey)");
    if (pub !== PROJECT_OTA_PUBKEY) fail(`this key (public ${pub}) is not the project key in relay/src/projectkey.ts`);
    process.stdout.write(signImage(key, args[1], args[2], readFileSync(args[0])) + "\n");
  } else if (cmd === "pubkey" && args.length === 0) {
    process.stdout.write(Buffer.from(publicKeyRaw(loadKey(file, false).key)).toString("hex") + "\n");
  } else if (cmd === "wake-image" && args.length === 2) {
    const tmp = mkdtempSync(join(tmpdir(), "openhomehub-wake-"));
    try {
      const m = defaultModel(tmp, loadKey(WAKE_KEY_FILE(), true).key, DEFAULT_BOT);
      writeFileSync(args[0], storeImage([{ ...m, bot: DEFAULT_BOT, bytes: readFileSync(m.file) }], Number(args[1])));
    } finally { rmSync(tmp, { recursive: true, force: true }); }
  } else fail("usage: ota-sign.ts header <out.h> | sign [--legacy] <image.bin> <board> <version> | release-sign <image.bin> <board> <version> | pubkey | wake-image <out.bin> <partition size>");
} catch (e) { fail((e as Error).message); }
