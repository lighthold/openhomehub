// CPace, the balanced PAKE of draft-irtf-cfrg-cpace-21, with the ristretto255 group and SHA-512 (the draft's
// recommended suite, section 8.3), initiator-responder mode. Pairing (pairing.ts) runs it with the six-digit code as
// the password: each side derives a generator from the code, the session and both identities, sends a random multiple
// of it, and both get the same key only if they used the same code. A share is a uniformly random group element
// whatever the code, so the messages give an attacker nothing to test codes against offline: one run, one guess.
// The firmware has the same functions over libsodium (firmware/openhomehub/cpace.h); both pass the draft's test vectors
// (test/cpace.test.ts, firmware/openhomehub/pair_host) and each other's (pair_host/vectors.ts).
// ristretto255 comes from @noble/curves (Node has no ristretto255): deriveToCurve() is RFC 9496's element derivation,
// the same map as libsodium's crypto_core_ristretto255_from_hash().
import { createHash, createHmac, randomBytes, timingSafeEqual } from "node:crypto";
import { ristretto255, ristretto255_hasher } from "@noble/curves/ed25519.js";

const Point = ristretto255.Point;
export const CPACE_DSI = Buffer.from("CPaceRistretto255");
const S_IN_BYTES = 128;                                   // SHA-512's input block

const sha512 = (...parts: Uint8Array[]) => { const h = createHash("sha512"); for (const p of parts) h.update(p); return h.digest(); };

// The draft's prepend_len (LEB128 length, then the bytes) and lv_cat.
export function prependLen(b: Uint8Array): Buffer {
  const len: number[] = [];
  let n = b.length;
  do { len.push(n < 128 ? n : (n & 0x7f) | 0x80); n >>>= 7; } while (n);
  return Buffer.concat([Buffer.from(len), b]);
}
export const lvCat = (...parts: Uint8Array[]) => Buffer.concat(parts.map(prependLen));

// generator_string(DSI, PRS, CI, sid, s_in_bytes): the zero padding fills the first hash block after DSI and PRS.
export function generatorString(prs: Uint8Array, ci: Uint8Array, sid: Uint8Array): Buffer {
  const zpad = Math.max(0, S_IN_BYTES - 1 - prependLen(prs).length - prependLen(CPACE_DSI).length);
  return lvCat(CPACE_DSI, prs, Buffer.alloc(zpad), ci, sid);
}
export type CPacePoint = InstanceType<typeof Point>;
export const generator = (prs: Uint8Array, ci: Uint8Array, sid: Uint8Array): CPacePoint =>
  ristretto255_hasher.deriveToCurve!(sha512(generatorString(prs, ci, sid)));

// sample_scalar() as the draft recommends: 32 random bytes with the bits above 252 cleared, little-endian. Below the
// group order by construction; zero (a chance of 2^-252) is drawn again.
export function sampleScalar(): bigint {
  for (;;) {
    const b = randomBytes(32);
    b[31] &= 0x0f;
    const y = scalarFromBytes(b);
    if (y) return y;
  }
}
export const scalarFromBytes = (le: Uint8Array) => BigInt("0x" + (Buffer.from(le).reverse().toString("hex") || "0"));

export const share = (y: bigint, g: CPacePoint): Uint8Array => g.multiply(y).toBytes();

// scalar_mult_vfy(y, X): null for an encoding that is not a ristretto255 point and for the identity (the draft's G.I),
// where the protocol must abort.
export function scalarMultVfy(y: bigint, X: Uint8Array): Uint8Array | null {
  let p: CPacePoint;
  try { p = Point.fromBytes(X); } catch { return null; }
  const k = p.multiply(y);
  return k.is0() ? null : k.toBytes();
}

// ISK = H(lv_cat(DSI || "_ISK", sid, K) || transcript_ir(Ya, ADa, Yb, ADb)).
export const isk = (sid: Uint8Array, K: Uint8Array, Ya: Uint8Array, ADa: Uint8Array, Yb: Uint8Array, ADb: Uint8Array) =>
  sha512(lvCat(Buffer.concat([CPACE_DSI, Buffer.from("_ISK")]), sid, K), lvCat(Ya, ADa), lvCat(Yb, ADb));

// Key confirmation as in the draft's section 10.4: mac_key = H("CPaceMac" || sid || ISK), tags are HMAC-SHA-512 over
// lv_cat() of what the sender sent (pairing.ts adds the keys it hands over to the relay's tag).
export const macKey = (sid: Uint8Array, ISK: Uint8Array) => sha512(Buffer.from("CPaceMac"), sid, ISK);
export const confirmTag = (key: Uint8Array, ...parts: Uint8Array[]) => createHmac("sha512", key).update(lvCat(...parts)).digest();
export function tagOk(key: Uint8Array, hex: unknown, ...parts: Uint8Array[]): boolean {
  if (typeof hex !== "string" || !/^[0-9a-f]{128}$/.test(hex)) return false;
  return timingSafeEqual(confirmTag(key, ...parts), Buffer.from(hex, "hex"));
}
