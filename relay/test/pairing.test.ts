// Pairing (pairing.ts, server.ts /pair and /id, configfile.ts) with a fake device speaking the firmware's side of the
// exchange (firmware/openhomehub/pairing.cpp with cpace.h), and the mDNS advert (advertise.ts) with a fake dns-sd.
import { EventEmitter } from "node:events";
import { generateKeyPairSync } from "node:crypto";
import { mkdtempSync, readFileSync, rmSync, statSync, writeFileSync } from "node:fs";
import type http from "node:http";
import type { AddressInfo } from "node:net";
import { tmpdir } from "node:os";
import { join } from "node:path";
import WebSocket from "ws";
import { afterEach, describe, expect, it, vi } from "vitest";
import { Advert, advertArgs, type Child } from "../src/advertise.ts";
import { defaults, devicesOf, type Config } from "../src/config.ts";
import { pairDevice, unpairDevice } from "../src/configfile.ts";
import { Firmware } from "../src/firmware.ts";
import { generator, sampleScalar, scalarMultVfy, share } from "../src/cpace.ts";
import { deviceTag, endpoint, fingerprint, idMessage, idSignatureOk, identityOf, MAX_HELLOS_PER_IP, MAX_WRONG, PAIR_TTL_MS, pairContext,
         pairMacKey, pairShare, Pairing, relayTag, type NewDevice } from "../src/pairing.ts";
import { createServer, type Devices } from "../src/server.ts";
import { sleep } from "./fakes.ts";

const OTA = "ab".repeat(32), CONTROL = "control-token-0123456789";
let srv: http.Server | null = null, dirs: string[] = [], pairing: Pairing | null = null;
afterEach(async () => {
  vi.useRealTimers();
  pairing?.close(); pairing = null;
  if (srv) await new Promise(r => { srv!.closeAllConnections(); srv!.close(r); });
  srv = null;
  for (const d of dirs) rmSync(d, { recursive: true, force: true });
  dirs = [];
});

const key = generateKeyPairSync("ed25519").privateKey, identity = identityOf(key);

async function relay(o: { existing?: Config["devices"]; add?(d: NewDevice): void } = {}) {
  const dir = mkdtempSync(join(tmpdir(), "pairing-test-")); dirs.push(dir);
  const cfg = defaults(dir);
  cfg.devices = o.existing ?? [];
  writeFileSync(cfg.file, JSON.stringify({ port: 8787, devices: cfg.devices, home: { place: "Example City" } }, null, 2), { mode: 0o600 });
  const attached: string[] = [], logs: Record<string, unknown>[] = [], added: NewDevice[] = [];
  const devices: Devices = { attach: (ws, token) => { attached.push(token); ws.send(JSON.stringify({ proto: 5 })); }, offerFirmware: () => {}, reports: () => [] };
  pairing = new Pairing({ identity, log: e => logs.push(e as Record<string, unknown>),
    add: d => { added.push(d); o.add?.(d); const { entry, replaced } = pairDevice(cfg, d); const dev = devicesOf(cfg).find(x => x.token === entry.token)!;
                return { token: entry.token, id: dev.id, name: dev.name, replaced }; } });
  srv = createServer(cfg, devices, new Firmware(join(dir, "fw")), e => logs.push(e as Record<string, unknown>),
                     { pairing, identity, controlToken: CONTROL, unpair: async id => !!unpairDevice(cfg, id) });
  await new Promise<void>(r => srv!.listen(0, "127.0.0.1", r));
  const port = (srv.address() as AddressInfo).port;
  const confirm = (body: object, token = CONTROL) => fetch(`http://127.0.0.1:${port}/pair`, { method: "POST", body: JSON.stringify(body),
    headers: { authorization: `Bearer ${token}`, "content-type": "application/json" } })
    .then(async r => { const t = await r.text(); let out: Record<string, unknown>; try { out = JSON.parse(t); } catch { out = { text: t }; } return { status: r.status, out }; });
  return { cfg, dir, port, at: `127.0.0.1:${port}`, attached, logs, added, confirm };
}

// The firmware's side (pairing.cpp with cpace.h): hello, answer the relay's share with its own and a tag, check the
// keys' tag.
const hex = (b: Uint8Array) => Buffer.from(b).toString("hex");
class FakeDevice {
  ws: WebSocket; got: Record<string, any>[] = []; closed: number | null = null;
  dn = "0123456789abcdef0123456789abcdef"; rn = ""; id = ""; hw = "A1B2C3";
  code: string; at: string; mk: Uint8Array | null = null; Ya: Uint8Array = new Uint8Array();
  constructor(port: number, code = "123456", at = `127.0.0.1:${port}`, path = "/pair") {
    this.code = code; this.at = at;
    this.ws = new WebSocket(`ws://127.0.0.1:${port}${path}`);
    this.ws.on("message", d => this.onMessage(JSON.parse(String(d))));
    this.ws.on("close", c => { this.closed = c; });
    this.ws.on("error", () => {});
  }
  opened() { return new Promise<void>(r => this.ws.readyState === 1 ? r() : this.ws.once("open", () => r())); }
  async hello(extra: object = {}) {
    await this.opened();
    this.ws.send(JSON.stringify({ t: "pair_hello", v: 2, board: "cube-mini", fw: "0.9", hw: this.hw, dn: this.dn, ...extra }));
  }
  private onMessage(m: Record<string, any>) {
    this.got.push(m);
    if (m.pair?.rn) { this.rn = m.pair.rn; this.id = m.pair.id; }
    if (m.pair?.Y) {
      const ctx = pairContext(this.dn, this.rn, this.hw, this.at, Buffer.from(this.id, "hex"));
      const yb = sampleScalar(), Yb = pairShare(this.code, ctx, yb);
      this.Ya = Buffer.from(m.pair.Y, "hex");
      this.mk = pairMacKey(ctx, yb, this.Ya, Yb, "device");
      this.ws.send(JSON.stringify({ t: "pair_proof", Y: hex(Yb), mac: this.mk ? deviceTag(this.mk, Yb) : "00".repeat(64) }));
    }
  }
  paired() { return this.got.find(m => m.paired)?.paired as { token: string; ota: string; mac: string } | undefined; }
  keysOk() { const p = this.paired(); return !!p && !!this.mk && relayTag(this.mk, this.Ya, p.token, p.ota) === p.mac; }
}
const until = async (pred: () => boolean, ms = 3000) => { for (const t0 = Date.now(); !pred(); await sleep(5)) if (Date.now() - t0 > ms) throw new Error("timed out"); };

describe("pairing", () => {
  it("pairs a waiting device: the token is written into config.json like a hand-made entry and works on /ws", async () => {
    const r = await relay({ existing: [{ token: "kitchen-token-0123456789", name: "Küche", room: "kitchen" }] });
    const dev = new FakeDevice(r.port); await dev.hello();
    await until(() => !!dev.rn);
    const res = await r.confirm({ code: "123456", name: "Kinderzimmer", room: "kids room", ota: OTA });
    expect(res).toEqual({ status: 200, out: { ok: true, id: "kinderzimmer", name: "Kinderzimmer", board: "cube-mini", address: "127.0.0.1", replaced: false } });
    await until(() => !!dev.paired() && dev.closed !== null);
    const p = dev.paired()!;
    expect(dev.id).toBe(Buffer.from(identity.pub).toString("hex"));
    expect(p.ota).toBe(OTA);
    expect(dev.keysOk()).toBe(true);
    const file = JSON.parse(readFileSync(r.cfg.file, "utf8"));
    expect(file.devices).toEqual([{ token: "kitchen-token-0123456789", name: "Küche", room: "kitchen" },
                                  { token: p.token, name: "Kinderzimmer", room: "kids room", hw: "A1B2C3" }]);
    expect(file.home).toEqual({ place: "Example City" });                     // the rest of the file stays
    expect(statSync(r.cfg.file).mode & 0o777).toBe(0o600);
    expect(p.token.length).toBeGreaterThanOrEqual(16);
    const ws = new WebSocket(`ws://127.0.0.1:${r.port}/ws`, { headers: { authorization: `Bearer ${p.token}` } });
    // The relay can attach the socket before the client has seen the handshake's answer; closing it then would
    // raise an unhandled "closed before the connection was established", so the client must be open first.
    await new Promise<void>((resolve, reject) => { ws.once("open", () => resolve()); ws.once("error", reject); });
    await until(() => r.attached.includes(p.token));
    ws.close();
    expect(JSON.stringify(r.logs)).not.toContain(p.token);
    expect(JSON.stringify(r.logs)).not.toContain("123456");
  });

  it("pairing the same chip again gives it a new token and keeps its id", async () => {
    const r = await relay({ existing: [{ token: "old-token-0123456789abc", name: "Küche", room: "kitchen", hw: "A1B2C3" }] });
    const dev = new FakeDevice(r.port); await dev.hello(); await until(() => !!dev.rn);
    const res = await r.confirm({ code: "123456", name: "Küche groß", room: "kitchen", ota: OTA });
    expect(res.out).toMatchObject({ ok: true, id: "kueche", replaced: true });
    const file = JSON.parse(readFileSync(r.cfg.file, "utf8"));
    expect(file.devices).toHaveLength(1);
    expect(file.devices[0]).toMatchObject({ name: "Küche groß", id: "kueche", hw: "A1B2C3" });
    expect(file.devices[0].token).not.toBe("old-token-0123456789abc");
    expect(devicesOf(r.cfg).map(d => d.token)).not.toContain("old-token-0123456789abc");
  });

  it("a wrong code: the device hears so, keeps waiting and gets nothing it could test codes against offline", async () => {
    const r = await relay();
    const dev = new FakeDevice(r.port, "654321"); await dev.hello(); await until(() => !!dev.rn);
    const res = await r.confirm({ code: "123456", name: "Küche", room: "", ota: OTA });
    expect(res.status).toBe(409);
    expect(res.out.code).toBe("wrong_code");
    await until(() => dev.got.some(m => m.pair?.fail));
    expect(dev.paired()).toBeUndefined();
    expect(r.added).toEqual([]);
    expect(JSON.parse(readFileSync(r.cfg.file, "utf8")).devices).toEqual([]);
    // Everything the relay sent: its nonce and identity key, its share, the refusal. No tag, nothing made with the
    // CPace key, so the only value that depends on the code is the share.
    expect(dev.got.map(m => Object.keys(m.pair ?? m).sort().join())).toEqual(["id,rn,ttl", "Y", "fail"]);
    expect(dev.got[2]).toEqual({ pair: { fail: "wrong_code" } });
    const Y = Buffer.from(dev.got[1].pair.Y, "hex");
    // The share is a fresh random multiple of the code's generator: for the right code it is neither the generator nor
    // a small multiple of it, and another run with the same code has another share.
    const ctx = pairContext(dev.dn, dev.rn, dev.hw, dev.at, identity.pub);
    const g = generator(Buffer.from("123456"), ctx.ci, ctx.sid);
    for (let k = 1n; k <= 64n; k++) expect(hex(share(k, g))).not.toBe(hex(Y));
    // An offline search over codes has nothing to compare: for every candidate the attacker's own key (its scalar
    // times the share) gives a tag that matches nothing the relay sent, the right code included.
    const yb = sampleScalar(), sent = JSON.stringify(dev.got);
    for (const c of ["123456", "654321", "000000", "999999"]) {
      const Yb = pairShare(c, ctx, yb), mk = pairMacKey(ctx, yb, Y, Yb, "device")!;
      expect(sent).not.toContain(relayTag(mk, Y, "", "").slice(0, 32));
      expect(sent).not.toContain(deviceTag(mk, Yb).slice(0, 32));
    }
    await r.confirm({ code: "123456", name: "Küche", room: "", ota: OTA });      // a second try: another share
    await until(() => dev.got.filter(m => m.pair?.Y).length === 2);
    expect(dev.got.filter(m => m.pair?.Y)[1].pair.Y).not.toBe(dev.got[1].pair.Y);
  });

  it("closes a connection after MAX_WRONG wrong codes", async () => {
    const r = await relay();
    const dev = new FakeDevice(r.port, "654321"); await dev.hello(); await until(() => !!dev.rn);
    for (let i = 0; i < MAX_WRONG; i++) expect((await r.confirm({ code: "123456", name: "Küche", room: "", ota: OTA })).out.code).toBe("wrong_code");
    await until(() => dev.closed !== null);
    expect(dev.closed).toBe(4403);
  });

  it("refuses a share that is not a point, and the identity, as a wrong code", async () => {
    const r = await relay();
    for (const Y of ["00".repeat(32), "ff".repeat(32)]) {
      const dev = new FakeDevice(r.port, "123456");
      dev.ws.removeAllListeners("message");
      dev.ws.on("message", d => { const m = JSON.parse(String(d)); dev.got.push(m); if (m.pair?.rn) dev.rn = m.pair.rn;
        if (m.pair?.Y) dev.ws.send(JSON.stringify({ t: "pair_proof", Y, mac: "00".repeat(64) })); });
      await dev.hello(); await until(() => !!dev.rn);
      expect((await r.confirm({ code: "123456", name: "Küche", room: "", ota: OTA })).out.code).toBe("wrong_code");
      dev.ws.close(); await until(() => dev.closed !== null && pairing!.waiting().length === 0);
    }
    expect(r.added).toEqual([]);
  });

  it("keys the device did not ask for do not pass its check", async () => {
    const r = await relay();
    const dev = new FakeDevice(r.port); await dev.hello(); await until(() => !!dev.rn);
    await r.confirm({ code: "123456", name: "Küche", room: "", ota: OTA });
    await until(() => !!dev.paired());
    expect(dev.keysOk()).toBe(true);
    const p = dev.paired()!;
    expect(relayTag(dev.mk!, dev.Ya, p.token + "x", p.ota)).not.toBe(p.mac);
    expect(relayTag(dev.mk!, dev.Ya, p.token, "cd".repeat(32))).not.toBe(p.mac);
  });

  it("a forwarded connection does not pair: the key binds the address the device dialled", async () => {
    const r = await relay();
    const dev = new FakeDevice(r.port, "123456", "192.0.2.66:8787"); await dev.hello(); await until(() => !!dev.rn);
    const res = await r.confirm({ code: "123456", name: "Küche", room: "", ota: OTA });
    expect(res.out.code).toBe("wrong_code");
    expect(r.added).toEqual([]);
  });

  it("a relay with another identity key does not pair: the key binds the identity the device saw", async () => {
    const r = await relay();
    const dev = new FakeDevice(r.port); await dev.hello(); await until(() => !!dev.rn);
    dev.id = Buffer.from(identityOf(generateKeyPairSync("ed25519").privateKey).pub).toString("hex");   // a swapped key
    expect((await r.confirm({ code: "123456", name: "Küche", room: "", ota: OTA })).out.code).toBe("wrong_code");
  });

  it("with several devices waiting, the one that shows the code pairs and the others count a wrong guess", async () => {
    const r = await relay();
    expect((await r.confirm({ code: "123456", name: "Küche", room: "", ota: OTA })).out.code).toBe("none_waiting");
    const a = new FakeDevice(r.port, "999999"), b = new FakeDevice(r.port, "123456");
    b.dn = "f".repeat(32); b.hw = "D4E5F6";
    await a.hello(); await b.hello(); await until(() => !!a.rn && !!b.rn);
    const res = await r.confirm({ code: "123456", name: "Küche", room: "", ota: OTA });
    expect(res.out).toMatchObject({ ok: true, board: "cube-mini" });
    await until(() => !!b.paired() && a.got.some(m => m.pair?.fail));
    expect(b.keysOk()).toBe(true);
    expect(a.paired()).toBeUndefined();
    expect(r.added.map(d => d.hw)).toEqual(["D4E5F6"]);
  });

  it("checks the request: control token from 127.0.0.1, six digits, a name, the OTA key", async () => {
    const r = await relay();
    expect((await r.confirm({ code: "123456", name: "Küche", ota: OTA }, "wrong-token-0123456789")).status).toBe(401);
    expect((await r.confirm({ code: "12345", name: "Küche", ota: OTA })).out.code).toBe("bad_request");
    expect((await r.confirm({ code: "123456", name: "", ota: OTA })).out.code).toBe("bad_request");
    expect((await r.confirm({ code: "123456", name: "Küche", ota: "" })).out.code).toBe("bad_request");
  });

  it("an unpaired connection gets nothing but the pairing exchange", async () => {
    const r = await relay();
    const dev = new FakeDevice(r.port); await dev.hello(); await until(() => !!dev.rn);
    dev.ws.send(JSON.stringify({ t: "hello", fw: "0.9", board: "orb" }));      // a device message: the connection ends
    await until(() => dev.closed !== null);
    expect(dev.closed).toBe(4403);
    expect(dev.got).toEqual([{ pair: { rn: dev.rn, id: Buffer.from(identity.pub).toString("hex"), ttl: PAIR_TTL_MS / 1000 } }]);
    expect(r.attached).toEqual([]);
    const plain = await new Promise<number>(res => {                            // and /ws without a token stays shut
      const ws = new WebSocket(`ws://127.0.0.1:${r.port}/ws`);
      ws.once("unexpected-response", (_q, resp) => res(resp.statusCode ?? 0)); ws.once("error", () => {});
    });
    expect(plain).toBe(401);
    const bad = new FakeDevice(r.port); await bad.hello({ dn: "short" });        // a malformed hello: closed at once
    await until(() => bad.closed !== null);
    expect(bad.got).toEqual([]);
  });

  it("limits hellos and waiting connections per address", async () => {
    const r = await relay();
    const a = new FakeDevice(r.port), b = new FakeDevice(r.port);
    await Promise.all([a.opened(), b.opened()]);
    const c = new FakeDevice(r.port);
    await until(() => c.closed !== null);                                       // a third waiting connection from one address
    expect(c.got).toEqual([{ pair_error: "busy" }]);
    expect(c.closed).toBe(4429);
    a.ws.close(); b.ws.close();
    await until(() => a.closed !== null && b.closed !== null);
    let refused = 0;
    for (let i = 0; i <= MAX_HELLOS_PER_IP; i++) {
      const d = new FakeDevice(r.port); await d.hello();
      await until(() => d.got.length > 0);
      if (d.got[0].pair_error === "busy") refused++;
      d.ws.close(); await until(() => d.closed !== null && pairing!.waiting().length === 0);
      await sleep(5);
    }
    expect(refused).toBe(1);                                                    // the eleventh hello in ten minutes
  });

  it("a code expires: the waiting connection closes after the time to live", async () => {
    vi.useFakeTimers({ toFake: ["setTimeout", "clearTimeout"] });
    const p = new Pairing({ identity, log: () => {}, add: () => { throw new Error("no"); } });
    const ws = new EventEmitter() as EventEmitter & { send(s: string): void; close(c: number): void; sent: string[]; code?: number };
    ws.sent = []; ws.send = s => { ws.sent.push(s); }; ws.close = c => { ws.code = c; };
    p.attach(ws as unknown as WebSocket, "192.0.2.20", "192.0.2.10:8787");
    ws.emit("message", Buffer.from(JSON.stringify({ t: "pair_hello", v: 2, board: "orb", fw: "0.9", hw: "ABCD", dn: "a".repeat(32) })), false);
    expect(p.waiting()).toHaveLength(1);
    vi.advanceTimersByTime(PAIR_TTL_MS - 1);
    expect(ws.code).toBeUndefined();
    vi.advanceTimersByTime(1);
    expect(ws.code).toBe(4408);
    expect(p.waiting()).toEqual([]);
    expect((await p.confirm({ code: "123456", name: "Küche", room: "", ota: OTA })).ok).toBe(false);
  });

  it("signs its identity only for the address the request came in on", async () => {
    const r = await relay();
    const n = "0f".repeat(16);
    const ok = await fetch(`http://127.0.0.1:${r.port}/id?n=${n}&at=${r.at}`);
    expect(ok.status).toBe(200);
    const { sig } = await ok.json() as { sig: string };
    expect(idSignatureOk(identity.pub, idMessage(n, r.at), sig)).toBe(true);
    expect(idSignatureOk(identity.pub, idMessage(n, "192.0.2.66:8787"), sig)).toBe(false);
    expect((await fetch(`http://127.0.0.1:${r.port}/id?n=${n}&at=192.0.2.66:8787`)).status).toBe(403);   // a forwarder's address
    expect((await fetch(`http://127.0.0.1:${r.port}/id?n=xyz&at=${r.at}`)).status).toBe(403);
  });

  it("unpairs: the entry leaves config.json and its token stops working", async () => {
    const r = await relay({ existing: [{ token: "kitchen-token-0123456789", name: "Küche", room: "kitchen" }] });
    const res = await fetch(`http://127.0.0.1:${r.port}/unpair`, { method: "POST", body: JSON.stringify({ id: "kueche" }), headers: { authorization: `Bearer ${CONTROL}` } });
    expect(res.status).toBe(200);
    expect(JSON.parse(readFileSync(r.cfg.file, "utf8")).devices).toEqual([]);
    const code = await new Promise<number>(res => {
      const ws = new WebSocket(`ws://127.0.0.1:${r.port}/ws`, { headers: { authorization: "Bearer kitchen-token-0123456789" } });
      ws.once("unexpected-response", (_q, resp) => res(resp.statusCode ?? 0)); ws.once("error", () => {});
    });
    expect(code).toBe(401);
  });

  it("writes addresses the way the device does", () => {
    expect(endpoint("::ffff:192.0.2.10", 8787)).toBe("192.0.2.10:8787");
    expect(endpoint("192.0.2.10", 8787)).toBe("192.0.2.10:8787");
    expect(endpoint("fe80::1", 8787)).toBe("[fe80::1]:8787");
  });

  // The firmware's host test (pair_host/vectors.ts) checks its side against values made with these functions.
  it("the CPace inputs and the identity message the firmware builds the same way", () => {
    const dn = "00112233445566778899aabbccddeeff", rn = "ffeeddccbbaa99887766554433221100", at = "192.0.2.10:8787";
    const ctx = pairContext(dn, rn, "A1B2C3", at, new Uint8Array(32).fill(7));
    expect(hex(ctx.sid)).toBe(dn + rn);
    expect(hex(ctx.ci)).toBe("13" + hex(Buffer.from("openhomehub-pair-v2")) + "20" + "07".repeat(32) + "06" + hex(Buffer.from("A1B2C3")) +
                             "0f" + hex(Buffer.from(at)));
    expect(idMessage("ab".repeat(16), at)).toBe(`openhomehub-relay-id-v1\nn=${"ab".repeat(16)}\nat=${at}\n`);
    expect(fingerprint(identity.pub)).toMatch(/^[0-9a-f]{16}$/);
    expect(scalarMultVfy(1n, share(1n, generator(Buffer.from("1"), ctx.ci, ctx.sid)))).not.toBeNull();
  });
});

describe("configfile", () => {
  it("refuses a pairing that would make the config invalid and leaves the file alone", async () => {
    const r = await relay({ existing: [{ token: "kitchen-token-0123456789", name: "Küche", room: "kitchen" }] });
    const before = readFileSync(r.cfg.file, "utf8");
    expect(() => pairDevice(r.cfg, { hw: "BEEF", name: "Küche", room: "" })).toThrow(/same id|id "kueche"/);
    expect(readFileSync(r.cfg.file, "utf8")).toBe(before);
  });
});

describe("advert", () => {
  class FakeChild extends EventEmitter implements Child { killed = false; kill() { this.killed = true; this.emit("exit", null); return true; } }
  it("starts dns-sd with the service and TXT, starts it again when it dies, and stops it", async () => {
    vi.useFakeTimers({ toFake: ["setTimeout", "clearTimeout"] });
    const calls: string[][] = [], children: FakeChild[] = [], logs: Record<string, unknown>[] = [];
    const a = new Advert({ name: "OpenHomeHub", port: 8787, txt: { v: "4", path: "/ws", pair: "/pair", id: "0123456789abcdef" },
      log: e => logs.push(e as Record<string, unknown>), available: () => true,
      spawn: (cmd, args) => { calls.push([cmd, ...args]); const c = new FakeChild(); children.push(c); return c; } });
    expect(a.start()).toBe(true);
    expect(calls).toEqual([["/usr/bin/dns-sd", "-R", "OpenHomeHub", "_openhomehub._tcp", "local", "8787", "v=4", "path=/ws", "pair=/pair", "id=0123456789abcdef"]]);
    expect(a.running()).toBe(true);
    children[0].emit("exit", 1);                                                // mDNSResponder restarted, say
    expect(a.running()).toBe(false);
    vi.advanceTimersByTime(1000);
    expect(calls).toHaveLength(2);
    children[1].emit("exit", 1);
    vi.advanceTimersByTime(1999);
    expect(calls).toHaveLength(2);                                              // the wait doubles
    vi.advanceTimersByTime(1);
    expect(calls).toHaveLength(3);
    a.stop();
    expect(children[2].killed).toBe(true);
    vi.advanceTimersByTime(120_000);
    expect(calls).toHaveLength(3);                                              // stopped stays stopped
    expect(logs.map(l => l.ev)).toContain("advert_stopped");
  });
  it("does nothing where there is no dns-sd", () => {
    const logs: Record<string, unknown>[] = [];
    const a = new Advert({ name: "x", port: 1, txt: {}, log: e => logs.push(e as Record<string, unknown>), available: () => false, spawn: () => { throw new Error("spawned"); } });
    expect(a.start()).toBe(false);
    expect(logs).toEqual([{ ev: "advert_unavailable", why: "no dns-sd" }]);
  });
  it("builds the dns-sd arguments", () => {
    expect(advertArgs("A", 1, { k: "v" })).toEqual(["-R", "A", "_openhomehub._tcp", "local", "1", "k=v"]);
  });
});
