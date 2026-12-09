// Prints test vectors for test_pair.c from the relay's own pairing code (relay/src/pairing.ts, cpace.ts), with a
// throwaway identity key made here: one "name=value" per line. The scalars are fixed so the C side, given the same
// device scalar, must produce the same share and tag byte for byte.
import { generateKeyPairSync } from "node:crypto";
import { scalarFromBytes } from "../../../relay/src/cpace.ts";
import { deviceTag, fingerprint, idMessage, identityOf, pairContext, pairMacKey, pairShare, relayTag } from "../../../relay/src/pairing.ts";

const dn = "00112233445566778899aabbccddeeff", rn = "ffeeddccbbaa99887766554433221100", at = "192.0.2.10:8787", code = "042917", hw = "A1B2C3D4E5F6";
const id = identityOf(generateKeyPairSync("ed25519").privateKey), nonce = "0f1e2d3c4b5a69788796a5b4c3d2e1f0";
const hex = (b: Uint8Array) => Buffer.from(b).toString("hex");
const token = "pairing-test-token-0123456789", ota = "ab".repeat(32);
const ya = "1f".repeat(31) + "05", yb = "2e".repeat(31) + "0a", rogueY = "3d".repeat(31) + "03";
const ctx = pairContext(dn, rn, hw, at, id.pub);
const Ya = pairShare(code, ctx, scalarFromBytes(Buffer.from(ya, "hex")));
const Yb = pairShare(code, ctx, scalarFromBytes(Buffer.from(yb, "hex")));
const mk = pairMacKey(ctx, scalarFromBytes(Buffer.from(ya, "hex")), Ya, Yb, "relay")!;
const out: Record<string, string> = {
  dn, rn, at, code, hw, nonce, token, ota,
  id: hex(id.pub), ci: hex(ctx.ci),
  ya, Ya: hex(Ya), yb, Yb: hex(Yb),
  device_tag: deviceTag(mk, Yb),
  keys_tag: relayTag(mk, Ya, token, ota),
  rogue_y: rogueY,                                       // a relay that guessed 111111
  rogue_Ya: hex(pairShare("111111", ctx, scalarFromBytes(Buffer.from(rogueY, "hex")))),
  id_sig: id.sign(idMessage(nonce, at)),
  fp: fingerprint(id.pub),
};
for (const [k, v] of Object.entries(out)) process.stdout.write(`${k}=${v}\n`);
