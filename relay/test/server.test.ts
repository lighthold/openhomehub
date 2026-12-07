// The LAN side (server.ts): health, the WebSocket upgrade and its token, and the firmware routes.
import { mkdtempSync, rmSync } from "node:fs";
import type http from "node:http";
import type { AddressInfo } from "node:net";
import { tmpdir } from "node:os";
import { join } from "node:path";
import WebSocket from "ws";
import { afterEach, describe, expect, it } from "vitest";
import { defaults } from "../src/config.ts";
import { Firmware } from "../src/firmware.ts";
import { createServer, type Devices } from "../src/server.ts";
import { fwImage, S3, SIG } from "./fixtures.ts";

const DEV = "device-token-0123456789", OTA = "ota-token-0123456789abc";
let srv: http.Server | null = null, dir = "";
afterEach(async () => {
  if (srv) await new Promise(r => { srv!.closeAllConnections(); srv!.close(r); });
  srv = null; if (dir) rmSync(dir, { recursive: true, force: true });
});

async function start(otaToken = OTA) {
  dir = mkdtempSync(join(tmpdir(), "server-test-"));
  const cfg = { ...defaults(dir), deviceTokens: [DEV, "second-device-token-xyz"], otaToken };
  const firmware = new Firmware(join(dir, "fw"));
  const attached: WebSocket[] = []; let offers = 0;
  const tokens: string[] = [];
  const reports: ReturnType<Devices["reports"]> = [];
  const clips: { token: string; kind: string; bot: string; bytes: number }[] = [];
  const devices: Devices = { attach: (ws, token) => { attached.push(ws as unknown as WebSocket); tokens.push(token); ws.send(JSON.stringify({ hi: 1 })); },
                             offerFirmware: () => { offers++; }, reports: () => reports,
                             wakeClip: (token, kind, bot, pcm) => { clips.push({ token, kind, bot, bytes: pcm.byteLength }); return bot === "kira" ? 204 : 404; } };
  const logs: object[] = [];
  srv = createServer(cfg, devices, firmware, e => logs.push(e));
  await new Promise<void>(r => srv!.listen(0, "127.0.0.1", r));
  const base = `http://127.0.0.1:${(srv.address() as AddressInfo).port}`;
  return { base, reports, firmware, attached, tokens, logs, clips, offers: () => offers };
}
const post = (base: string, path: string, body: Uint8Array, headers: Record<string, string>) =>
  fetch(base + path, { method: "POST", body, headers: { "content-type": "application/octet-stream", ...headers } });

describe("server", () => {
  it("answers health and refuses plain GETs on /ws", async () => {
    const { base } = await start();
    expect(await (await fetch(base + "/health")).text()).toBe("ok");
    expect((await fetch(base + "/ws")).status).toBe(426);
    expect((await fetch(base + "/nope")).status).toBe(404);
  });

  it("upgrades the WebSocket only with a configured device token, and logs no URL", async () => {
    const { base, attached, logs } = await start();
    const url = base.replace("http", "ws");
    const open = (q: string) => new Promise<number | "open">(res => {
      const ws = new WebSocket(url + q);
      ws.once("open", () => { res("open"); ws.close(); });
      ws.once("unexpected-response", (_r, resp) => res(resp.statusCode ?? 0));
      ws.once("error", () => {});
    });
    expect(await open("/ws?token=" + DEV)).toBe("open");
    expect(await open("/ws?token=second-device-token-xyz")).toBe("open");
    expect(await open("/ws?token=wrong")).toBe(401);
    expect(await open("/ws")).toBe(401);
    expect(await open("/other?token=" + DEV)).toBe(404);
    expect(attached.length).toBe(2);
    expect(JSON.stringify(logs)).not.toContain(DEV);
    expect(logs).toContainEqual({ ev: "ws_unauthorized" });
  });

  it("takes the device token from the Authorization header; the query string still works but is logged as deprecated", async () => {
    const { base, attached, tokens, logs } = await start();
    const url = base.replace("http", "ws");
    const open = (path: string, headers: Record<string, string> = {}) => new Promise<number | "open">(res => {
      const ws = new WebSocket(url + path, { headers });
      ws.once("open", () => { res("open"); ws.close(); });
      ws.once("unexpected-response", (_r, resp) => res(resp.statusCode ?? 0));
      ws.once("error", () => {});
    });
    expect(await open("/ws", { authorization: "Bearer " + DEV })).toBe("open");
    expect(logs.filter(l => (l as { ev: string }).ev === "token_in_query")).toEqual([]);
    expect(await open("/ws", { authorization: "Bearer wrong-token-0123456789" })).toBe(401);
    expect(await open("/ws?token=" + DEV, { authorization: "Bearer wrong-token-0123456789" })).toBe(401);   // the header decides
    expect(await open("/ws?token=" + DEV)).toBe("open");
    expect(logs).toContainEqual({ ev: "token_in_query", route: "ws", deprecated: true });
    expect(attached.length).toBe(2);
    expect(tokens).toEqual([DEV, DEV]);
    expect(JSON.stringify(logs)).not.toContain(DEV);
  });

  it("stores firmware per board with the OTA token and offers it", async () => {
    const { base, firmware, offers } = await start();
    const img = fwImage("cube");
    expect((await post(base, "/fw?board=cube", img, { "x-fw-version": "0.9" })).status).toBe(401);
    expect((await post(base, "/fw?board=cube", img, { authorization: "Bearer " + DEV, "x-fw-version": "0.9" })).status).toBe(401);
    const bad = await post(base, "/fw?board=cube", img, { authorization: "Bearer " + OTA, "x-fw-version": "nine" });
    expect([bad.status, await bad.text()]).toEqual([400, "x-fw-version must look like 0.5"]);
    const wrong = await post(base, "/fw?board=orb-mini", img, { authorization: "Bearer " + OTA, "x-fw-version": "0.9" });
    expect([wrong.status, await wrong.text()]).toEqual([400, "image is for another chip than the orb-mini board"]);
    const unsigned = await post(base, "/fw?board=cube", img, { authorization: "Bearer " + OTA, "x-fw-version": "0.9" });
    expect([unsigned.status, await unsigned.text()]).toEqual([400, "x-fw-sig missing: the image must be signed (ota_push.sh signs it)"]);
    const badSig = await post(base, "/fw?board=cube", img, { authorization: "Bearer " + OTA, "x-fw-version": "0.9", "x-fw-sig": "abc" });
    expect(badSig.status).toBe(400);
    const ok = await post(base, "/fw?board=cube", img, { authorization: "Bearer " + OTA, "x-fw-version": "0.9", "x-fw-sig": SIG });
    expect(ok.status).toBe(200);
    expect(await ok.json()).toMatchObject({ version: "0.9", size: 70_000, board: "cube" });
    expect(firmware.meta("cube")?.version).toBe("0.9");
    expect(offers()).toBe(1);
    const mini = await post(base, "/fw?board=orb-mini", fwImage("orb-mini", S3), { authorization: "Bearer " + OTA, "x-fw-version": "0.9.1", "x-fw-sig": SIG });
    expect(mini.status).toBe(200);
    expect(firmware.meta("cube")?.version).toBe("0.9");                 // boards are kept apart
  });

  it("shows the stored firmware and every device's report to the OTA token only", async () => {
    const { base, reports, firmware } = await start();
    firmware.put("orb", "1.2", fwImage("orb"), SIG);
    reports.push({ id: "kueche", name: "Küche", room: "kitchen", online: true, fw: "0.9", board: "cube", cam: true },
                 { id: "kinderzimmer", name: "Kinderzimmer", room: "kids room", online: false, fw: "1.1", board: "orb", cam: false });
    expect((await fetch(base + "/fw")).status).toBe(401);
    const r = await fetch(base + "/fw", { headers: { authorization: "Bearer " + OTA } });
    const j = await r.json() as { devices: { id: string }[] };
    expect(j).toMatchObject({ board: "orb", stored: { version: "1.2" }, device_fw: "1.1", device_board: "orb", device_cam: false });   // the orb
    expect(j.devices.map((d: { id: string }) => d.id)).toEqual(["kueche", "kinderzimmer"]);
  });

  it("accepts the tokens of the devices list as well as deviceTokens", async () => {
    dir = mkdtempSync(join(tmpdir(), "server-test-"));
    const cfg = { ...defaults(dir), devices: [{ token: "kitchen-token-0123456789", name: "Küche", room: "kitchen" }], deviceTokens: [DEV] };
    const tokens: string[] = [];
    srv = createServer(cfg, { attach: (ws, t) => { tokens.push(t); ws.close(); }, offerFirmware() {}, reports: () => [] }, new Firmware(join(dir, "fw")), () => {});
    await new Promise<void>(r => srv!.listen(0, "127.0.0.1", r));
    const url = `ws://127.0.0.1:${(srv.address() as AddressInfo).port}/ws`;
    const open = (token: string) => new Promise<number | "open">(res => {
      const ws = new WebSocket(url, { headers: { authorization: "Bearer " + token } });
      ws.once("open", () => res("open")); ws.once("unexpected-response", (_r, resp) => res(resp.statusCode ?? 0)); ws.once("error", () => {});
    });
    expect(await open("kitchen-token-0123456789")).toBe("open");
    expect(await open(DEV)).toBe("open");
    expect(await open("someone-elses-token-000")).toBe(401);
    expect(tokens).toEqual(["kitchen-token-0123456789", DEV]);
  });

  it("serves the image to the device token, per board", async () => {
    const { base, firmware } = await start();
    firmware.put("cube", "0.9", fwImage("cube"), SIG);
    expect((await fetch(base + "/fw/bin?board=cube&token=wrong")).status).toBe(401);
    expect((await fetch(base + `/fw/bin?board=orb&token=${DEV}`)).status).toBe(404);
    expect((await fetch(base + "/fw/bin?board=cube", { headers: { authorization: "Bearer wrong" } })).status).toBe(401);
    expect((await fetch(base + "/fw/bin?board=cube")).status).toBe(401);
    const h = await fetch(base + "/fw/bin?board=cube", { headers: { authorization: "Bearer " + DEV } });
    expect(h.status).toBe(200);
    await h.arrayBuffer();
    const r = await fetch(base + `/fw/bin?board=cube&token=${DEV}`);   // older firmware: still served, logged as deprecated
    expect(r.status).toBe(200);
    expect(r.headers.get("x-fw-version")).toBe("0.9");
    expect(r.headers.get("x-fw-sig")).toBe(SIG);
    expect(r.headers.get("content-length")).toBe("70000");
    expect(new Uint8Array(await r.arrayBuffer())[0]).toBe(0xe9);
  });

  it("takes a wake-word recording from a device token, up to 4 s", async () => {
    const { base, clips } = await start();
    const body = new Uint8Array(32000);
    expect((await post(base, "/ww/clip?kind=wake&bot=kira", body, {})).status).toBe(401);
    expect((await post(base, "/ww/clip?kind=wake&bot=kira", body, { authorization: "Bearer " + DEV })).status).toBe(204);
    expect(clips).toEqual([{ token: DEV, kind: "wake", bot: "kira", bytes: 32000 }]);
    expect((await post(base, "/ww/clip?kind=near&bot=lena", body, { authorization: "Bearer " + DEV })).status).toBe(404);
    expect((await post(base, "/ww/clip?kind=wake&bot=kira", new Uint8Array(4 * 32000 + 2), { authorization: "Bearer " + DEV })).status).toBe(413);
    expect(clips.length).toBe(2);
  });

  it("turns uploads off without an OTA token", async () => {
    const { base } = await start("");
    expect((await post(base, "/fw", fwImage("orb"), { authorization: "Bearer ", "x-fw-version": "1.0" })).status).toBe(401);
    expect((await fetch(base + "/fw", { headers: { authorization: "Bearer " } })).status).toBe(401);
  });

  it("refuses an oversized upload before reading it", async () => {
    const { base } = await start();
    const r = await fetch(base + "/fw?board=orb", { method: "POST", body: new Uint8Array(0x600001), headers: { authorization: "Bearer " + OTA, "x-fw-version": "1.0" } });
    expect(r.status).toBe(413);
  });
});
