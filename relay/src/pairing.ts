// Pairing: how a device built without a token (the installer's generic image, firmware/openhomehub/pair_proto.h) gets
// one, and how a paired device knows it talks to the relay it paired with.
//
// The device opens a WebSocket on /pair (no token) and shows a six-digit code on its screen. The owner reads the code
// and confirms it on the Mac (`npm run pair -- <code> --name <name> --room <room>`, scripts/pair.ts), which asks the
// running relay over 127.0.0.1 (POST /pair with the control token, server.ts). The code never crosses the network; it
// is the password of a CPace run (cpace.ts, draft-irtf-cfrg-cpace-21 over ristretto255):
//   device -> {"t":"pair_hello","v":2,"board","fw","hw","dn":<32 hex>}       dn: the device's nonce
//   relay  -> {"pair":{"rn":<32 hex>,"id":<64 hex>,"ttl":<s>}}                rn: the relay's nonce, id: its identity key
//   (the owner confirms the code on the Mac)
//   relay  -> {"pair":{"Y":Ya}}                                                the relay's share
//   device -> {"t":"pair_proof","Y":Yb,"mac":tag(Yb, "device")}                its share and key confirmation
//   relay  -> {"paired":{"token","ota","mac":tag(Ya, "relay", token, ota)}} and closes
//          |  {"pair":{"fail":"wrong_code"}}                                   the device's tag did not match
// Both sides derive the generator from the code, sid = dn || rn (this session) and CI = lv_cat(PAIR_PROTOCOL, id, hw,
// at): the relay's identity key, the device's id and "at", the relay's address as the device dialled it
// ("192.0.2.10:8787"; the relay takes its own end of the TCP connection). The tags are HMAC-SHA-512 with a key derived
// from the CPace key (the draft's section 10.4), so they match only when both used the same code, session,
// identities and address. A share is a random group element whatever the code: whoever sees the messages, a device
// that is not the owner's or a relay that answered the device's mDNS query in place of the owner's, can test one
// guess per run (by answering it) and nothing offline. The relay sends the keys only after the device's tag matched;
// the device stores them only after the relay's tag matched. A relay that forwards the device's connection to the
// owner's relay has another "at", and the keys do not match.
// When several devices wait, each gets its own run with the owner's code, and only the one that shows that code can
// answer it: the others count a wrong guess.
// With the token the device stores "id", the relay's identity key (the wake-model key, wakeword.ts: the device already
// checks the relay's wake-word models with it), and "ota", the owner's OTA signing key (otasign.ts; the pair script
// reads its public half, the relay never holds the private one). From then on, before it sends its token, the device
// asks GET /id?n=<nonce>&at=<address> and checks the relay's ed25519 signature over idMessage() with the pinned key;
// the relay signs only for its own address, so a host that took the relay's address or forwards to it cannot answer.
//
// An unpaired connection gets nothing but this exchange: its own socket server with a 1 KB message limit, no session,
// no token. Limits: codes live PAIR_TTL_MS on both sides; at most MAX_PENDING_PER_IP waiting connections per address
// and MAX_PENDING in all; MAX_HELLOS_PER_IP hellos per address in HELLO_WINDOW_MS; MAX_WRONG wrong codes close the
// connection (the device then makes a new code). The device has its own limit (pair_guard in pair_proto.h). Logs:
// events only, never a code, a share, a tag or a token.
import { createHash, createPublicKey, randomBytes, sign, verify, type KeyObject } from "node:crypto";
import type { WebSocket } from "ws";
import { confirmTag, generator, isk, lvCat, macKey, sampleScalar, scalarMultVfy, share, tagOk } from "./cpace.ts";
import { installedVersion } from "./logic.ts";

export const PAIR_PROTOCOL = "openhomehub-pair-v2";
export const CONTROL_TOKEN_FILE = "control.token";       // in the data folder: the pair script's key to POST /pair
export const ID_PROTOCOL = "openhomehub-relay-id-v1";
export const PAIR_TTL_MS = 5 * 60_000;
export const PROOF_TIMEOUT_MS = 15_000;
export const MAX_PENDING = 8, MAX_PENDING_PER_IP = 2, MAX_HELLOS_PER_IP = 10, HELLO_WINDOW_MS = 10 * 60_000, MAX_WRONG = 5;
export const PAIR_CLOSE_LIMIT = 4429, PAIR_CLOSE_DONE = 4000, PAIR_CLOSE_EXPIRED = 4408, PAIR_CLOSE_REFUSED = 4403;
const HEX32 = /^[0-9a-f]{32}$/, HEX64 = /^[0-9a-f]{64}$/, CODE = /^\d{6}$/;
export const AD_RELAY = Buffer.from("relay"), AD_DEVICE = Buffer.from("device");

// The CPace inputs of one pairing (each value checked by the caller: hex nonces, hw as the hello carries it).
export function pairContext(dn: string, rn: string, hw: string, at: string, id: Uint8Array) {
  return { sid: Buffer.from(dn + rn, "hex"), ci: lvCat(Buffer.from(PAIR_PROTOCOL), id, Buffer.from(hw), Buffer.from(at)) };
}
// The tags, over lv_cat(): the device's over its share, the relay's over its share and the keys it hands over.
export const deviceTag = (mk: Uint8Array, Yb: Uint8Array) => confirmTag(mk, Yb, AD_DEVICE).toString("hex");
export const relayTag = (mk: Uint8Array, Ya: Uint8Array, token: string, ota: string) =>
  confirmTag(mk, Ya, AD_RELAY, Buffer.from(token), Buffer.from(ota)).toString("hex");
// The key confirmation key from one's own scalar y and the other side's share (Ya: the relay's, Yb: the device's); null
// when that share is not a ristretto255 point or gives the identity (the draft's abort).
export function pairMacKey(ctx: { sid: Uint8Array }, y: bigint, Ya: Uint8Array, Yb: Uint8Array, mine: "relay" | "device") {
  const K = scalarMultVfy(y, mine === "relay" ? Yb : Ya);
  return K && macKey(ctx.sid, isk(ctx.sid, K, Ya, AD_RELAY, Yb, AD_DEVICE));
}
export const pairShare = (code: string, ctx: { sid: Uint8Array; ci: Uint8Array }, y: bigint): Uint8Array => share(y, generator(Buffer.from(code), ctx.ci, ctx.sid));
export const idMessage = (nonce: string, at: string) => `${ID_PROTOCOL}\nn=${nonce}\nat=${at}\n`;

// "host:port" of one end of a TCP connection, the way the device writes the address it dialled: IPv4 as a.b.c.d (the
// IPv4-mapped IPv6 form Node reports is unwrapped), IPv6 in brackets.
export function endpoint(address: string | undefined, port: number | undefined): string {
  let a = address ?? "";
  if (a.startsWith("::ffff:") && a.includes(".")) a = a.slice(7);
  return a.includes(":") ? `[${a}]:${port ?? 0}` : `${a}:${port ?? 0}`;
}

// The relay's identity: an ed25519 key it already has (the wake-model key). fp: what the mDNS advert carries so a
// paired device recognises its relay among several (advertise.ts).
export type Identity = { pub: Uint8Array; fp: string; sign(msg: string): string };
export function identityOf(key: KeyObject): Identity {
  const der = createPublicKey(key).export({ type: "spki", format: "der" });
  const pub = new Uint8Array(der.subarray(der.length - 32));
  return { pub, fp: fingerprint(pub), sign: msg => sign(null, Buffer.from(msg), key).toString("hex") };
}
export const fingerprint = (pub: Uint8Array) => createHash("sha256").update(pub).digest("hex").slice(0, 16);
const SPKI_ED25519 = Buffer.from("302a300506032b6570032100", "hex");
export function idSignatureOk(pub: Uint8Array, msg: string, sigHex: string): boolean {
  if (pub.length !== 32 || !/^[0-9a-f]{128}$/.test(sigHex)) return false;
  return verify(null, Buffer.from(msg), createPublicKey({ key: Buffer.concat([SPKI_ED25519, pub]), format: "der", type: "spki" }), Buffer.from(sigHex, "hex"));
}

// GET /id: the signature, only over the address the request came in on (null: refuse).
export function answerId(identity: Identity, nonce: string, at: string, local: string): string | null {
  return HEX32.test(nonce) && at === local ? identity.sign(idMessage(nonce, at)) : null;
}

// What the owner gives on the Mac, and what the household makes of it (household.ts pairDevice).
export type PairRequest = { code: string; name: string; room: string; ota: string };
export type NewDevice = { hw: string; board: string; name: string; room: string };
export type Added = { token: string; id: string; name: string; replaced: boolean };
// address: where the paired device connected from, for the owner to compare with the one on its screen (SECURITY.md).
export type PairResult = { ok: true; id: string; name: string; board: string; address: string; replaced: boolean }
  | { ok: false; code: "bad_request" | "none_waiting" | "busy" | "wrong_code" | "timeout" | "gone" | "refused"; message: string };

export type PairDeps = {
  identity: Identity;
  add(d: NewDevice): Added;                          // writes the device into config.json and starts its session
  log(ev: object): void;
  now?(): number;
};

type Failed = { ok: false; p: Pending; why: "wrong" | "timeout" | "gone" };
type Won = { ok: true; p: Pending; mk: Uint8Array; Ya: Uint8Array };
type Run = Won | Failed;

type Pending = {
  ws: WebSocket; ip: string; at: string; since: number;
  hello?: { dn: string; rn: string; board: string; fw: string; hw: string };
  wrong: number; timer: ReturnType<typeof setTimeout>;
  answer?(m: Record<string, unknown>): void;         // a confirm waits for the device's reply
};

export class Pairing {
  private pending = new Set<Pending>();
  private hellos = new Map<string, number[]>();      // per address: when it said hello
  private confirming = false;
  private d: PairDeps;
  constructor(d: PairDeps) { this.d = d; }
  private now() { return this.d.now?.() ?? Date.now(); }

  waiting(): { board: string; since: number }[] {
    return [...this.pending].filter(p => p.hello).map(p => ({ board: p.hello!.board, since: p.since }));
  }

  // A WebSocket on /pair. ip: the device's address; at: the relay's end of the connection (endpoint()).
  attach(ws: WebSocket, ip: string, at: string) {
    const mine = [...this.pending].filter(p => p.ip === ip).length;
    if (this.pending.size >= MAX_PENDING || mine >= MAX_PENDING_PER_IP) {
      this.d.log({ ev: "pair_refused", why: "too_many_waiting" });
      try { ws.send(JSON.stringify({ pair_error: "busy" })); ws.close(PAIR_CLOSE_LIMIT, "busy"); } catch { /* gone */ }
      return;
    }
    const p: Pending = { ws, ip, at, since: this.now(), wrong: 0, timer: setTimeout(() => this.drop(p, PAIR_CLOSE_EXPIRED, "expired"), PAIR_TTL_MS) };
    this.pending.add(p);
    ws.on("message", (data, binary) => this.onMessage(p, binary ? null : String(data)));
    ws.on("close", () => this.forget(p));
    ws.on("error", () => this.forget(p));
  }

  private forget(p: Pending) {
    clearTimeout(p.timer);
    this.pending.delete(p);
    p.answer?.({ t: "gone" });
  }
  private drop(p: Pending, code: number, why: string) {
    this.d.log({ ev: "pair_closed", why });
    this.forget(p);
    try { p.ws.close(code, why); } catch { /* gone */ }
  }
  private send(p: Pending, m: object) { try { p.ws.send(JSON.stringify(m)); } catch { /* gone */ } }

  private onMessage(p: Pending, text: string | null) {
    let m: Record<string, unknown>;
    try { m = text ? JSON.parse(text) : null; } catch { m = {}; }
    if (!m || typeof m !== "object") return this.drop(p, PAIR_CLOSE_REFUSED, "not_pairing");
    if (m.t === "pair_hello" && !p.hello) {
      const t = this.now(), recent = (this.hellos.get(p.ip) ?? []).filter(x => t - x < HELLO_WINDOW_MS);
      recent.push(t); this.hellos.set(p.ip, recent);
      if (recent.length > MAX_HELLOS_PER_IP) { this.send(p, { pair_error: "busy" }); return this.drop(p, PAIR_CLOSE_LIMIT, "rate"); }
      const dn = String(m.dn ?? ""), board = String(m.board ?? ""), hw = String(m.hw ?? "");
      if (m.v !== 2 || !HEX32.test(dn) || !/^[a-z0-9-]{1,16}$/.test(board) || !/^[0-9A-F]{4,16}$/.test(hw))
        return this.drop(p, PAIR_CLOSE_REFUSED, "bad_hello");
      const fw = installedVersion(m.fw) ?? "";
      p.hello = { dn, rn: randomBytes(16).toString("hex"), board, fw, hw };
      this.d.log({ ev: "pair_waiting", board, fw });
      this.send(p, { pair: { rn: p.hello.rn, id: Buffer.from(this.d.identity.pub).toString("hex"), ttl: Math.round(PAIR_TTL_MS / 1000) } });
      return;
    }
    if (m.t === "pair_proof" && p.answer) return p.answer(m);
    this.drop(p, PAIR_CLOSE_REFUSED, "not_pairing");            // anything else: an unpaired connection gets nothing
  }

  // The owner typed a code on the Mac.
  async confirm(r: PairRequest): Promise<PairResult> {
    const name = r.name.trim(), room = r.room.trim();
    if (!CODE.test(r.code)) return { ok: false, code: "bad_request", message: "the code has six digits" };
    if (!name || name.length > 32 || /[\n\r"\\]/.test(name) || room.length > 32 || /[\n\r"\\]/.test(room))
      return { ok: false, code: "bad_request", message: "give the device a name (and a room) of up to 32 characters" };
    if (!HEX64.test(r.ota)) return { ok: false, code: "bad_request", message: "the OTA public key is missing" };
    if (this.confirming) return { ok: false, code: "busy", message: "another pairing is being confirmed" };
    const ready = [...this.pending].filter(p => p.hello && !p.answer);
    if (!ready.length) return { ok: false, code: "none_waiting", message: "no device is waiting to pair (it shows a code on its screen when it is)" };
    this.confirming = true;
    try {
      this.d.log({ ev: "pair_confirm", waiting: ready.length });
      const why: Failed["why"][] = [];
      // The first run that pairs wins; the others finish on their own (a wrong guess still counts).
      const won = await new Promise<Won | null>(res => {
        let left = ready.length, done = false;
        for (const p of ready) void this.offer(p, r.code).then(run => {
          if (run.ok && !done) { done = true; return res(run); }
          if (!run.ok) { why.push(run.why); this.failed(run); }
          if (--left === 0 && !done) { done = true; res(null); }
        });
      });
      if (!won) {
        if (why.includes("wrong")) return { ok: false, code: "wrong_code", message: "no waiting device shows this code (or it reached this relay through another address)" };
        if (why.includes("timeout")) return { ok: false, code: "timeout", message: "the device did not answer" };
        return { ok: false, code: "gone", message: "the device went away" };
      }
      const p = won.p, h = p.hello!;
      let added: Added;
      try { added = this.d.add({ hw: h.hw, board: h.board, name, room }); }
      catch (e) { this.drop(p, PAIR_CLOSE_REFUSED, "not_added"); return { ok: false, code: "refused", message: (e as Error).message }; }
      this.send(p, { paired: { token: added.token, ota: r.ota, mac: relayTag(won.mk, won.Ya, added.token, r.ota) } });
      this.d.log({ ev: "paired", dev: added.id, board: h.board, replaced: added.replaced });
      setTimeout(() => this.drop(p, PAIR_CLOSE_DONE, "paired"), 200);   // let the message go out first
      const address = p.ip.startsWith("::ffff:") ? p.ip.slice(7) : p.ip;
      return { ok: true, id: added.id, name: added.name, board: h.board, address, replaced: added.replaced };
    } finally { this.confirming = false; }
  }

  // One CPace run with a waiting device: the relay's share out, the device's share and tag back.
  private offer(p: Pending, code: string): Promise<Run> {
    const h = p.hello!, ctx = pairContext(h.dn, h.rn, h.hw, p.at, this.d.identity.pub);
    const ya = sampleScalar(), Ya = pairShare(code, ctx, ya);
    return new Promise<Run>(res => {
      const timer = setTimeout(() => { p.answer = undefined; res({ ok: false, p, why: "timeout" }); }, PROOF_TIMEOUT_MS);
      p.answer = m => {
        clearTimeout(timer); p.answer = undefined;
        if (m.t === "gone") return res({ ok: false, p, why: "gone" });
        const Yb = typeof m.Y === "string" && HEX64.test(m.Y) ? Buffer.from(m.Y, "hex") : null;
        const mk = Yb && pairMacKey(ctx, ya, Ya, Yb, "relay");
        if (mk && Yb && tagOk(mk, m.mac, Yb, AD_DEVICE)) return res({ ok: true, p, mk, Ya });
        res({ ok: false, p, why: "wrong" });
      };
      this.send(p, { pair: { Y: Buffer.from(Ya).toString("hex") } });
    });
  }

  // A run that did not pair: the device hears that its code was not the one typed (it counts that itself), and a
  // connection that guessed MAX_WRONG times or did not answer is closed.
  private failed(run: Failed) {
    const p = run.p;
    if (run.why === "timeout") return this.drop(p, PAIR_CLOSE_EXPIRED, "no_proof");
    if (run.why !== "wrong") return;
    this.d.log({ ev: "pair_wrong_code" });
    this.send(p, { pair: { fail: "wrong_code" } });
    if (++p.wrong >= MAX_WRONG) this.drop(p, PAIR_CLOSE_REFUSED, "wrong_codes");
  }

  close() { for (const p of [...this.pending]) this.drop(p, 1001, "relay_stopping"); }
}
