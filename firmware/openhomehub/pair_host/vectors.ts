// Prints test vectors for test_pair.c from the relay's own pairing code (relay/src/pairing.ts), with a throwaway
// identity key made here: one "name=value" per line.
import { generateKeyPairSync } from "node:crypto";
import { fingerprint, idMessage, identityOf, pairMessage, pairTag } from "../../../relay/src/pairing.ts";

const dn = "00112233445566778899aabbccddeeff", rn = "ffeeddccbbaa99887766554433221100", at = "192.0.2.10:8787", code = "042917";
const id = identityOf(generateKeyPairSync("ed25519").privateKey), nonce = "0f1e2d3c4b5a69788796a5b4c3d2e1f0";
const keys = { token: "pairing-test-token-0123456789", id: Buffer.from(id.pub).toString("hex"), ota: "ab".repeat(32) };
const out: Record<string, string> = {
  dn, rn, at, code, nonce,
  relay_tag: pairTag(code, pairMessage("relay", dn, rn, at)),
  device_tag: pairTag(code, pairMessage("device", dn, rn, at)),
  keys_tag: pairTag(code, pairMessage("keys", dn, rn, at, keys)),
  token: keys.token, id: keys.id, ota: keys.ota,
  id_sig: id.sign(idMessage(nonce, at)),
  fp: fingerprint(id.pub),
};
for (const [k, v] of Object.entries(out)) process.stdout.write(`${k}=${v}\n`);
