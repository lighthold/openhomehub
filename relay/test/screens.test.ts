// Extra screens (screens.ts): validation where a screen enters, the agent's tools, the HTTP API (screenapi.ts), a button
// press that becomes an agent turn on that device, and devices on the old protocol that get nothing. With the fakes of
// household.test.ts: a kitchen Cube that announces screens and a kids' room Orb Mini on older firmware.
import { mkdtempSync, rmSync } from "node:fs";
import type http from "node:http";
import type { AddressInfo } from "node:net";
import { tmpdir } from "node:os";
import { join } from "node:path";
import type { WebSocket } from "ws";
import { afterEach, describe, expect, it } from "vitest";
import { defaults, type Config } from "../src/config.ts";
import { PROTOCOL } from "../src/device.ts";
import { Firmware } from "../src/firmware.ts";
import { Household } from "../src/household.ts";
import { parseScreen, screenCaps, ScreenBoard, wire, LIMITS, type Screen } from "../src/screens.ts";
import { createServer } from "../src/server.ts";
import { FakeBrain, FakeStt, FakeTts, FakeWs, sleep } from "./fakes.ts";

const KITCHEN = "kitchen-token-0123456789", KIDS = "kids-room-token-0123456789", KEY = "screen-api-key-0123456789";
const CAPS = { max: 8, items: 6, buttons: 2 };
let cleanup: (() => unknown)[] = [];
afterEach(async () => { for (const c of cleanup.reverse()) await c(); cleanup = []; });

const pv = { title: "PV", items: [{ type: "value", label: "Jetzt", value: "3.2", unit: "kW" }, { type: "progress", label: "Akku", percent: 76.4, value: "76 %" },
  { type: "row", text: "Wärmepumpe", value: "an", dot: "on" }, { type: "text", text: "Überschuss ab 11 Uhr" }],
  buttons: [{ label: "Prognose", ask: "Wie viel Strom erzeugt die PV-Anlage heute noch?" }] };

function house(over?: (c: Config) => void) {
  const dir = mkdtempSync(join(tmpdir(), "screens-test-"));
  cleanup.push(() => rmSync(dir, { recursive: true, force: true }));
  const cfg = defaults(dir);
  cfg.devices = [{ token: KITCHEN, name: "Küche", room: "kitchen" }, { token: KIDS, name: "Kinderzimmer", room: "kids room" }];
  cfg.timezone = "UTC";
  over?.(cfg);
  const brains: Record<string, FakeBrain> = {}, logs: Record<string, unknown>[] = [];
  const household = new Household({
    cfg, firmware: new Firmware(join(dir, "fw")), log: e => logs.push(e as Record<string, unknown>), mcpUrl: "http://127.0.0.1:9/mcp",
    stt: () => new FakeStt(), tts: () => new FakeTts(), voices: () => [],
    makeBrain: (_a, _o, owner) => (brains[owner] = new FakeBrain()),
  });
  cleanup.push(() => household.close());
  const ws: Record<string, FakeWs> = {};
  for (const [id, token] of [["kueche", KITCHEN], ["kinderzimmer", KIDS]]) {
    ws[id] = new FakeWs();
    cleanup.push(() => ws[id].emit("close"));
    household.attach(ws[id] as unknown as WebSocket, token);
  }
  const session = (id: string) => household.byId(id)!.session;
  const hello = async () => {
    await session("kueche").onMessage(JSON.stringify({ t: "hello", fw: "0.9", board: "cube", touch: true, screens: CAPS }));
    await session("kinderzimmer").onMessage(JSON.stringify({ t: "hello", fw: "0.8", board: "orb-mini" }));   // protocol 3 firmware
  };
  const screensOf = (id: string) => ws[id].json().filter(m => m.screen || m.screen_rm);
  return { dir, cfg, household, brains, logs, ws, session, hello, screensOf };
}

describe("screens: validation where a screen enters", () => {
  it("accepts the four item types and folds what the fonts can show", () => {
    const r = parseScreen("pv", { ...pv, title: "Łódź PV" });
    expect(r.ok).toBe(true);
    if (!r.ok) return;
    expect(r.value.title).toBe("Lódz PV");                  // ó is Latin-1, Ł and ź fold
    expect(r.value.items[1]).toEqual({ type: "progress", label: "Akku", percent: 76, value: "76 %" });
    expect(r.value.buttons).toEqual([{ label: "Prognose", ask: "Wie viel Strom erzeugt die PV-Anlage heute noch?" }]);
  });
  it("refuses oversize texts, characters the device cannot show, too many items or buttons, bad ids and values", () => {
    const err = (id: unknown, s: object) => { const r = parseScreen(id, s); return r.ok ? "ok" : r.error; };
    expect(err("pv", { ...pv, title: "x".repeat(LIMITS.title + 1) })).toMatch(/title is longer than 24/);
    expect(err("pv", { ...pv, items: [{ type: "text", text: "y".repeat(LIMITS.text + 1) }] })).toMatch(/items\[0\]\.text is longer/);
    expect(err("pv", { ...pv, title: "Sonne ☀️" })).toMatch(/character the device cannot show \(U\+2600\)/);
    expect(err("pv", { ...pv, items: [{ type: "text", text: "a\nb" }] })).toMatch(/control character/);
    expect(err("pv", { ...pv, items: Array(LIMITS.items + 1).fill({ type: "text", text: "a" }) })).toMatch(/at most 6 items/);
    expect(err("pv", { ...pv, buttons: Array(3).fill({ label: "a", ask: "b" }) })).toMatch(/at most 2 buttons/);
    expect(err("pv", { ...pv, items: [] })).toMatch(/at least one item/);
    expect(err("pv", { ...pv, items: [{ type: "chart" }] })).toMatch(/type must be one of/);
    expect(err("pv", { ...pv, items: [{ type: "progress", percent: 140 }] })).toMatch(/percent must be/);
    expect(err("pv", { ...pv, items: [{ type: "row", text: "a", dot: "red" }] })).toMatch(/dot must be/);
    expect(err("pv", { ...pv, buttons: [{ label: "Los" }] })).toMatch(/ask must be the question/);
    expect(err("PV!", pv)).toMatch(/^id must be/);
    expect(err("", pv)).toMatch(/^id must be/);
  });
  it("reads what a device can show from hello, capped, and cuts a screen to it", () => {
    expect(screenCaps({ max: 4, items: 4, buttons: 1 })).toEqual({ max: 4, items: 4, buttons: 1 });
    expect(screenCaps({ max: 99, items: 99, buttons: 9 })).toEqual({ max: 8, items: 6, buttons: 2 });
    expect(screenCaps(undefined)).toBeNull();
    expect(screenCaps({ max: 0, items: 4 })).toBeNull();
    const s = parseScreen("pv", pv) as { ok: true; value: Screen };
    expect(wire(s.value, { max: 4, items: 2, buttons: 0 })).toEqual({ screen: { id: "pv", title: "PV", buttons: [],
      items: [{ t: "value", l: "Jetzt", v: "3.2", u: "kW" }, { t: "bar", l: "Akku", p: 76, v: "76 %" }] } });
  });
});

describe("screens: devices, tools and buttons", () => {
  it("the agent's tool shows a screen; the device on the old protocol gets nothing", async () => {
    const h = house();
    await h.hello();
    expect(h.ws.kueche.json().find(m => m.proto)).toEqual({ proto: PROTOCOL });
    expect(PROTOCOL).toBeGreaterThanOrEqual(4);                          // screens came with 4; 5 added pairing
    const tools = h.session("kueche").tools().map(t => t.name);
    expect(tools).toContain("show_screen");
    const r = await h.session("kueche").callTool("show_screen", { id: "pv", target: "all", ...pv });
    expect(r.text).toMatch(/Shown on Küche/);
    expect(r.text).toMatch(/Not shown on Kinderzimmer: its firmware cannot show extra screens/);
    expect(h.screensOf("kueche")).toEqual([wire((parseScreen("pv", pv) as { ok: true; value: Screen }).value, CAPS)]);
    expect(h.screensOf("kinderzimmer")).toEqual([]);
    // The same screen again is not sent again; a change is.
    await h.session("kueche").callTool("show_screen", { id: "pv", ...pv });
    expect(h.screensOf("kueche").length).toBe(1);
    await h.session("kueche").callTool("show_screen", { id: "pv", ...pv, title: "PV-Anlage" });
    expect(h.screensOf("kueche").length).toBe(2);
    expect((await h.session("kueche").callTool("show_screen", { id: "pv", title: "PV", items: [{ type: "text", text: "🙂" }] })).text).toMatch(/was not shown: .*cannot show/);
    expect((await h.session("kueche").callTool("show_screen", { id: "agents", ...pv })).text).toMatch(/belongs to the relay/);
    expect((await h.session("kueche").callTool("remove_screen", { id: "pv" })).text).toBe("Removed from Küche.");
    expect(h.screensOf("kueche").at(-1)).toEqual({ screen_rm: "pv" });
    // Nothing of a screen is logged.
    expect(JSON.stringify(h.logs)).not.toMatch(/PV|Jetzt|Prognose|pv/);
  });

  it("a reconnecting device gets its screens again after hello, up to what it can show", async () => {
    const h = house();
    await h.hello();
    for (const id of ["a", "b", "c"]) await h.session("kueche").callTool("show_screen", { id, ...pv });
    const again = new FakeWs(); cleanup.push(() => again.emit("close"));
    h.ws.kueche.emit("close");
    h.household.attach(again as unknown as WebSocket, KITCHEN);
    await h.session("kueche").onMessage(JSON.stringify({ t: "hello", fw: "0.9", board: "cube-mini", screens: { max: 2, items: 4, buttons: 1 } }));
    const got = again.json().filter(m => m.screen).map(m => m.screen);
    expect(got.map(s => s.id)).toEqual(["a", "b"]);
    expect(got[0].items.length).toBe(4);
    expect(got[0].buttons).toEqual(["Prognose"]);
    expect((await h.session("kueche").callTool("show_screen", { id: "d", ...pv })).text).toMatch(/as many extra screens as it can show/);
  });

  it("a button press becomes an agent turn with the button's question on that device, never a relay command", async () => {
    const h = house();
    await h.hello();
    await h.session("kueche").callTool("show_screen", { id: "pv", ...pv, buttons: [{ label: "Neu", ask: "Neues Gespräch" }, { label: "Prognose", ask: "How much power will the panels make today?" }] });
    await h.session("kueche").onMessage(JSON.stringify({ t: "screen_button", id: "pv", b: 1 }));
    const brain = h.brains.kueche;
    for (let i = 0; i < 200 && h.ws.kueche.states().at(-1) !== "idle"; i++) await sleep(5);
    expect(brain.inputs.map(i => i.text)).toEqual(["How much power will the panels make today?"]);
    expect(h.ws.kueche.states()).toEqual(["thinking", "speaking", "idle"]);
    // "Neues Gespräch" as a button is a question to the agent, not the relay's voice command.
    await h.session("kueche").onMessage(JSON.stringify({ t: "screen_button", id: "pv", b: 0 }));
    for (let i = 0; i < 200 && brain.inputs.length < 2; i++) await sleep(5);
    expect(brain.inputs[1].text).toBe("Neues Gespräch");
    expect(brain.newConversations).toBe(0);
    // Unknown screen or button: nothing happens.
    await h.session("kueche").onMessage(JSON.stringify({ t: "screen_button", id: "pv", b: 7 }));
    await h.session("kinderzimmer").onMessage(JSON.stringify({ t: "screen_button", id: "pv", b: 1 }));
    await sleep(30);
    expect(brain.inputs.length).toBe(2);
    expect(h.brains.kinderzimmer?.inputs.length ?? 0).toBe(0);
    expect(h.logs.filter(l => l.ev === "screen_button").map(l => l.result)).toEqual(["asked", "asked", "unknown", "unknown"]);
  });

  it("expires a screen after its time", async () => {
    let now = 1_000_000;
    const sent: object[] = [];
    const board = new ScreenBoard(() => [{ id: "k", name: "Küche", online: () => true, caps: () => CAPS, send: m => sent.push(m) }], () => {}, () => now);
    cleanup.push(() => board.close());
    board.set(["k"], (parseScreen("pv", pv) as { ok: true; value: Screen }).value, "api", 60);
    expect(board.has("k", "pv")).toBe(true);
    now += 61_000;
    (board as unknown as { expire(): void }).expire();
    expect(board.has("k", "pv")).toBe(false);
    expect(sent.at(-1)).toEqual({ screen_rm: "pv" });
  });
});

describe("screens: the HTTP API", () => {
  async function serve(key: string) {
    const h = house(c => { c.screens.apiKey = key; });
    await h.hello();
    const srv: http.Server = createServer(h.cfg, h.household, new Firmware(join(h.dir, "fw2")), e => h.logs.push(e as Record<string, unknown>));
    await new Promise<void>(r => srv.listen(0, "127.0.0.1", () => r()));
    cleanup.push(() => new Promise(r => srv.close(r)));
    const base = `http://127.0.0.1:${(srv.address() as AddressInfo).port}`;
    const call = (method: string, path: string, body?: unknown, auth: string | null = KEY) =>
      fetch(base + path, { method, headers: { ...(auth ? { authorization: `Bearer ${auth}` } : {}), "content-type": "application/json" },
                           ...(body === undefined ? {} : { body: typeof body === "string" ? body : JSON.stringify(body) }) });
    return { ...h, call };
  }

  it("needs the key: none, a wrong one, and an API without a key are refused", async () => {
    const h = await serve(KEY);
    expect((await h.call("PUT", "/api/screens/pv", pv, null)).status).toBe(401);
    expect((await h.call("PUT", "/api/screens/pv", pv, "wrong-key-0123456789000")).status).toBe(401);
    expect((await h.call("GET", "/api/screens", undefined, null)).status).toBe(401);
    expect(h.screensOf("kueche")).toEqual([]);
    expect(h.logs.filter(l => l.ev === "screen_api_unauthorized").length).toBe(3);
    const off = await serve("");
    expect((await off.call("PUT", "/api/screens/pv", pv)).status).toBe(403);
  });

  it("sets, lists and removes a screen per device name or room; refuses what does not fit", async () => {
    const h = await serve(KEY);
    const r = await h.call("PUT", "/api/screens/pv", { ...pv, devices: ["kitchen", "Kinderzimmer", "garage"] });
    expect(r.status).toBe(200);
    expect(await r.json()).toEqual({ shown: ["Küche"], later: [], full: [], old: ["Kinderzimmer"], unknown: ["garage"] });
    expect(h.screensOf("kueche").at(-1)!.screen.title).toBe("PV");
    expect(await (await h.call("GET", "/api/screens")).json()).toEqual({ screens: [{ id: "pv", source: "api", devices: ["Küche"] }] });
    const bad = await h.call("PUT", "/api/screens/pv", { ...pv, items: Array(7).fill({ type: "text", text: "a" }) });
    expect([bad.status, ((await bad.json()) as { error: string }).error]).toEqual([400, "at most 6 items"]);
    expect((await h.call("PUT", "/api/screens/pv", "{not json")).status).toBe(400);
    expect((await h.call("PUT", "/api/screens/pv", { ...pv, devices: "garage" })).status).toBe(404);
    expect((await h.call("PUT", "/api/screens/agents", pv)).status).toBe(409);
    expect((await h.call("PUT", "/api/screens/pv", "x".repeat(20_000))).status).toBe(413);
    const del = await h.call("DELETE", "/api/screens/pv?device=Küche");
    expect([del.status, await del.json()]).toEqual([200, { removed: ["Küche"] }]);
    expect(h.screensOf("kueche").at(-1)).toEqual({ screen_rm: "pv" });
    expect((await h.call("DELETE", "/api/screens/pv")).status).toBe(404);
  });
});
