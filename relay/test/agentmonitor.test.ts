// The agent monitor (agentmonitor.ts): OpenCode session state from a snapshot and recorded events of the background
// service's /api/event stream (shapes from https://opencode.ai/docs/openapi.json), the screen it makes, and the whole
// loop against a fake OpenCode service (service.json, Basic auth, SSE). The relay's own sessions never show.
import { mkdtempSync, rmSync, writeFileSync } from "node:fs";
import http from "node:http";
import type { AddressInfo } from "node:net";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { afterEach, describe, expect, it } from "vitest";
import { age, AgentMonitor, monitorScreen, readRegistration, relayDirs, SessionTracker, type OcEvent, type OcSession } from "../src/agentmonitor.ts";
import type { Screen } from "../src/screens.ts";
import { sleep } from "./fakes.ts";

const T0 = 1_780_000_000_000;
const RELAY = "/Users/you/Library/Application Support/openhomehub";
const ignore = relayDirs([RELAY, `${RELAY}/workspace`]);
const ses = (id: string, dir: string, title: string, extra: Partial<OcSession> = {}): OcSession =>
  ({ id, title, location: { directory: dir }, time: { created: T0 - 3_600_000, updated: T0 - 600_000 }, ...extra });
const ev = (type: string, data: Record<string, unknown>, at = T0): OcEvent => ({ type, created: at, data });

let cleanup: (() => unknown)[] = [];
afterEach(async () => { for (const c of cleanup.reverse()) await c(); cleanup = []; });

describe("agent monitor: state from OpenCode's events", () => {
  it("maps a recorded event sequence to working, waiting and done", () => {
    const t = new SessionTracker(ignore);
    t.seed({ sessions: [ses("ses_a", "/Users/you/src/api", "Fix the login tests"), ses("ses_old", "/Users/you/src/web", "Old one", { time: { created: T0 - 9e6, updated: T0 - 7_200_000 } }),
                        ses("ses_relay", `${RELAY}/workspace`, "Wie spät ist es?")], active: [], waiting: [] }, T0);
    expect(t.rows(T0, 30 * 60_000).map(r => [r.id, r.state])).toEqual([["ses_a", "done"]]);   // the old one is past keepDone; the relay's never shows
    const steps: [OcEvent, string][] = [
      [ev("session.execution.started", { sessionID: "ses_a" }, T0 + 1000), "working"],
      [ev("session.created", { sessionID: "ses_child", parentID: "ses_a", location: { directory: "/Users/you/src/api" }, slug: "x", projectID: "p", version: "2" }, T0 + 2000), "working"],
      [ev("session.execution.started", { sessionID: "ses_child" }, T0 + 2100), "working"],
      [ev("permission.asked", { id: "per_1", sessionID: "ses_child", action: "bash", resources: ["npm test"] }, T0 + 3000), "waiting"],
      [ev("permission.replied", { sessionID: "ses_child", requestID: "per_1", reply: "once" }, T0 + 9000), "working"],
      [ev("session.execution.succeeded", { sessionID: "ses_child" }, T0 + 20_000), "working"],
      [ev("form.created", { form: { id: "frm_1", sessionID: "ses_a", title: "Which branch?", fields: [] } }, T0 + 21_000), "waiting"],
      [ev("form.replied", { id: "frm_1", sessionID: "ses_a", answer: {} }, T0 + 25_000), "working"],
      [ev("session.status", { sessionID: "ses_a", status: { type: "idle" } }, T0 + 30_000), "done"],
    ];
    for (const [e, state] of steps) {
      t.apply(e, T0);
      const rows = t.rows(T0 + 31_000, 30 * 60_000);
      expect([e.type, rows.find(r => r.id === "ses_a")?.state]).toEqual([e.type, state]);
      expect(rows.map(r => r.id)).not.toContain("ses_child");          // a subagent's session counts for its parent
    }
    expect(t.apply(ev("session.renamed", { sessionID: "ses_a", title: "Login tests green" }), T0)).toBe("changed");
    expect(t.rows(T0, 60_000)[0]).toMatchObject({ project: "api", title: "Login tests green", state: "done", since: T0 + 30_000 });
    // Events about sessions it has not seen ask for a snapshot; the relay's own are ignored.
    expect(t.apply(ev("session.execution.started", { sessionID: "ses_new" }), T0)).toBe("unknown");
    expect(t.apply(ev("session.created", { sessionID: "ses_dev", location: { directory: `${RELAY}/workspace` }, slug: "y", projectID: "p", version: "2" }), T0)).toBe("same");
    expect(t.apply(ev("session.execution.failed", { sessionID: "ses_a", error: {} }, T0 + 40_000), T0)).toBe("changed");
    expect(t.rows(T0 + 41_000, 60_000)[0]).toMatchObject({ state: "done", failed: true });
    expect(t.apply(ev("session.deleted", { sessionID: "ses_a" }), T0)).toBe("changed");
    expect(t.rows(T0, 60_000)).toEqual([]);
  });

  it("makes the screen: waiting first, then working, then done; 'nothing running' when empty", () => {
    const rows = [
      { id: "1", project: "web", title: "Ship it", state: "done" as const, since: T0 - 120_000, failed: false },
      { id: "2", project: "api", title: "Fix the login tests", state: "waiting" as const, since: T0 - 30_000, failed: false },
      { id: "3", project: "relay", title: "Screens 🚀", state: "working" as const, since: T0 - 3 * 3_600_000, failed: false },
    ].sort((a, b) => ({ waiting: 0, working: 1, done: 2 })[a.state] - ({ waiting: 0, working: 1, done: 2 })[b.state]);
    expect(monitorScreen(rows, T0, "en")).toEqual({ id: "agents", title: "OpenCode", buttons: [], items: [
      { type: "row", dot: "warn", text: "api: Fix the login tests", value: "<1m" },
      { type: "row", dot: "on", text: "relay: Screens", value: "3h" },
      { type: "row", dot: "off", text: "web: Ship it", value: "2m" }] });
    expect(monitorScreen([], T0, "de").items).toEqual([{ type: "text", text: "Nichts läuft gerade" }]);
    const many = Array.from({ length: 9 }, (_, i) => ({ ...rows[0], id: String(i) }));
    const s = monitorScreen(many, T0, "en");
    expect(s.items.length).toBe(6);
    expect(s.items.at(-1)).toEqual({ type: "text", text: "and 4 more" });
    expect([age(59_000), age(61_000), age(47 * 3_600_000), age(50 * 3_600_000)]).toEqual(["<1m", "1m", "47h", "2d"]);
  });

  it("trusts only a loopback service URL", () => {
    const dir = mkdtempSync(join(tmpdir(), "monitor-reg-")); cleanup.push(() => rmSync(dir, { recursive: true, force: true }));
    const f = join(dir, "service.json");
    writeFileSync(f, JSON.stringify({ id: "x", url: "http://127.0.0.1:49374", pid: 42, password: "pw" }));
    expect(readRegistration(f)).toEqual({ url: "http://127.0.0.1:49374", pid: 42, password: "pw" });
    writeFileSync(f, JSON.stringify({ url: "http://198.51.100.7:49374", password: "pw" }));
    expect(readRegistration(f)).toBeNull();
    expect(readRegistration(join(dir, "missing.json"))).toBeNull();
  });
});

// A fake OpenCode background service: the routes the monitor reads, Basic auth "opencode:<password>", and an SSE stream
// the test writes events into.
async function fakeOpenCode(password: string) {
  const streams: http.ServerResponse[] = [], auths: string[] = [];
  const state = { sessions: [] as OcSession[], active: {} as Record<string, { type: "running" }>, perms: {} as Record<string, { id: string; sessionID: string }[]> };
  const srv = http.createServer((req, res) => {
    auths.push(req.headers.authorization ?? "");
    if (req.headers.authorization !== "Basic " + Buffer.from(`opencode:${password}`).toString("base64")) { res.writeHead(401).end(); return; }
    const url = new URL(req.url ?? "/", "http://x"), json = (b: unknown) => res.writeHead(200, { "content-type": "application/json" }).end(JSON.stringify(b));
    if (url.pathname === "/api/info") return json({ version: "2.5.0", pid: 4242, urls: [], paths: { tmp: "/tmp" } });
    if (url.pathname === "/api/session") return json({ data: state.sessions, cursor: {} });
    if (url.pathname === "/api/session/active") return json({ data: state.active });
    const m = /^\/api\/session\/([^/]+)\/(permission|form)$/.exec(url.pathname);
    if (m) return json({ data: m[2] === "permission" ? state.perms[m[1]] ?? [] : [] });
    if (url.pathname === "/api/event") {
      expect(url.searchParams.getAll("types")).toContain("permission.asked");
      res.writeHead(200, { "content-type": "text/event-stream" }); res.write(": hi\n\n"); streams.push(res); return;
    }
    res.writeHead(404).end();
  });
  await new Promise<void>(r => srv.listen(0, "127.0.0.1", () => r()));
  const url = `http://127.0.0.1:${(srv.address() as AddressInfo).port}`;
  const send = (e: OcEvent) => { for (const s of streams) s.write(`event: ${e.type}\ndata: ${JSON.stringify(e)}\n\n`); };
  return { srv, url, state, send, streams, auths, close: () => { for (const s of streams) s.destroy(); srv.closeAllConnections(); return new Promise(r => srv.close(r)); } };
}

describe("agent monitor: against a fake OpenCode service", () => {
  it("reads service.json, takes a snapshot, follows the event stream and hides the screen when the service goes", async () => {
    const dir = mkdtempSync(join(tmpdir(), "monitor-")); cleanup.push(() => rmSync(dir, { recursive: true, force: true }));
    const oc = await fakeOpenCode("fake-pass");
    cleanup.push(() => oc.close());
    const now = Date.now();
    oc.state.sessions = [ses("ses_a", "/Users/you/src/api", "Fix the login tests", { time: { created: now - 60_000, updated: now - 30_000 } }),
                         ses("ses_dev", `${RELAY}/workspace`, "Wie spät ist es?", { time: { created: now, updated: now } })];
    oc.state.active = { ses_a: { type: "running" }, ses_dev: { type: "running" } };
    oc.state.perms = { ses_a: [{ id: "per_1", sessionID: "ses_a" }] };
    const file = join(dir, "service.json");
    writeFileSync(file, JSON.stringify({ id: "svc", version: "2.5.0", url: oc.url, pid: 4242, password: "fake-pass" }));
    const shown: (Screen | null)[] = [], logs: object[] = [];
    const mon = new AgentMonitor({ serviceFile: file, keepDoneMinutes: 30, lang: "en", ignore, show: s => shown.push(s), log: e => logs.push(e), retryMs: 50, resyncMs: 60_000 });
    cleanup.push(() => mon.stop());
    mon.start();
    const until = async (pred: () => boolean) => { for (let i = 0; i < 400 && !pred(); i++) await sleep(5); expect(pred()).toBe(true); };
    await until(() => shown.length > 0 && oc.streams.length > 0);
    expect(shown.at(-1)!.items).toEqual([{ type: "row", dot: "warn", text: "api: Fix the login tests", value: "<1m" }]);
    oc.send(ev("permission.replied", { sessionID: "ses_a", requestID: "per_1", reply: "once" }, Date.now()));
    await until(() => (shown.at(-1)?.items[0] as { dot?: string }).dot === "on");
    oc.send(ev("session.execution.succeeded", { sessionID: "ses_a" }, Date.now()));
    await until(() => (shown.at(-1)?.items[0] as { dot?: string }).dot === "off");
    // A session it does not know yet: a new snapshot brings it in.
    oc.state.sessions.push(ses("ses_b", "/Users/you/src/web", "Deploy", { time: { created: Date.now(), updated: Date.now() } }));
    oc.state.active = { ses_b: { type: "running" } };
    oc.send(ev("session.execution.started", { sessionID: "ses_b" }, Date.now()));
    await until(() => shown.at(-1)!.items.length === 2);
    expect(shown.at(-1)!.items[0]).toMatchObject({ dot: "on", text: "web: Deploy" });
    // The service stops: the screen goes away.
    await oc.close();
    await until(() => shown.at(-1) === null);
    expect(oc.auths.every(a => a.startsWith("Basic "))).toBe(true);
    const log = JSON.stringify(logs);
    expect(log).toMatch(/"state":"connected"/);
    expect(log).not.toMatch(/login|Deploy|fake-pass|src/);
  });

  it("never starts or trusts a service that is not there or answers for another pid", async () => {
    const dir = mkdtempSync(join(tmpdir(), "monitor-")); cleanup.push(() => rmSync(dir, { recursive: true, force: true }));
    const oc = await fakeOpenCode("fake-pass");
    cleanup.push(() => oc.close());
    const file = join(dir, "service.json");
    writeFileSync(file, JSON.stringify({ url: oc.url, pid: 1, password: "fake-pass" }));   // a stale registration
    const shown: (Screen | null)[] = [];
    const mon = new AgentMonitor({ serviceFile: join(dir, "none.json"), keepDoneMinutes: 30, lang: "en", ignore, show: s => shown.push(s), log: () => {}, retryMs: 20 });
    cleanup.push(() => mon.stop());
    mon.start();
    const stale = new AgentMonitor({ serviceFile: file, keepDoneMinutes: 30, lang: "en", ignore, show: s => shown.push(s), log: () => {}, retryMs: 20 });
    cleanup.push(() => stale.stop());
    stale.start();
    await sleep(120);
    expect(shown.length).toBeGreaterThan(0);
    expect(shown.every(s => s === null)).toBe(true);
    expect(oc.auths.length).toBeGreaterThan(0);                     // it asked /api/info and stopped there
  });
});
