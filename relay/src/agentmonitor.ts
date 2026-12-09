// The agent monitor: one extra screen ("agents", screens.ts) with the owner's OpenCode sessions on this Mac: per
// session the project and title, whether it works, waits for the owner (a permission or a question) or is done, and
// for how long. Off by default (config agentMonitor.enabled): it shows the titles of the owner's sessions, and a device
// in the kids' room need not; agentMonitor.devices limits it to some devices.
//
// Where the state comes from: OpenCode 2 runs one background service per user that every OpenCode client (the TUI,
// `opencode run`, the desktop app) talks to. It registers itself in $XDG_STATE_HOME/opencode/service.json (default
// ~/.local/state/opencode/service.json) with its URL, pid and a password for HTTP Basic auth (user "opencode"); clients
// check GET /api/info before they trust it (OpenCode packages/client/src/service-probe.ts). The monitor reads that file,
// never starts the service, and talks only to a loopback URL:
//   - a snapshot: GET /api/session (newest 100), GET /api/session/active (the sessions whose agent runs now), and for
//     each running one GET /api/session/<id>/permission and /form (what waits for the owner);
//   - then live: GET /api/event, an SSE stream of the service's events (session.created, .renamed, .execution.*,
//     .status, .idle, .deleted, .archived, permission.asked/.replied, form.created/.replied/.cancelled), applied as they
//     come (SessionTracker.apply); an event about a session the monitor does not know brings a new snapshot.
//   - a snapshot every minute keeps the ages current and repairs anything the stream missed (it is volatile by
//     contract: events during a reconnect are lost).
// No service, or one that does not answer: the screen goes away, and the monitor looks again every 30 s.
// The relay's own sessions (the devices' agents, which run in agent.cwd inside the relay's data directory) are never
// shown. API reference: https://opencode.ai/docs/server/ (OpenAPI: https://opencode.ai/docs/openapi.json).
// Logging: whether it is connected and how many sessions it shows; never titles, directories or the password.
import { readFileSync } from "node:fs";
import { homedir } from "node:os";
import { basename, join, relative, isAbsolute } from "node:path";
import type { Screen, Item } from "./screens.ts";
import { LIMITS } from "./screens.ts";
import { screenText } from "./logic.ts";

export type Registration = { url: string; password?: string; pid?: number };
// The fields of OpenCode's Session.Info the monitor reads.
export type OcSession = { id: string; parentID?: string; title?: string; location?: { directory?: string }; outcome?: string;
                          time?: { created?: number; updated?: number; busy?: number; idle?: number } };
export type OcEvent = { type: string; created?: number; data?: Record<string, unknown> };
export type Snapshot = { sessions: OcSession[]; active: string[]; waiting: { sessionID: string; id: string }[] };
export type State = "working" | "waiting" | "done";
export type Row = { id: string; project: string; title: string; state: State; since: number; failed: boolean };

type S = { id: string; parent: string; title: string; dir: string; running: boolean; failed: boolean; at: number };

// OpenCode's times are milliseconds; seconds would be a date in 1970.
const ms = (t: unknown, fallback: number) => typeof t === "number" && Number.isFinite(t) ? (t < 1e12 ? t * 1000 : t) : fallback;
const str = (v: unknown) => typeof v === "string" ? v : "";

// The sessions and what waits for the owner, from a snapshot and the event stream.
export class SessionTracker {
  private s = new Map<string, S>();
  private waits = new Map<string, string>();                 // permission or form id -> session id
  private ignore: (dir: string) => boolean;
  constructor(ignore: (dir: string) => boolean) { this.ignore = ignore; }

  seed(snap: Snapshot, now: number) {
    this.s.clear(); this.waits.clear();
    const active = new Set(snap.active);
    for (const x of snap.sessions) {
      const dir = str(x.location?.directory);
      if (!x.id || this.ignore(dir)) continue;
      const t = x.time ?? {};
      this.s.set(x.id, { id: x.id, parent: str(x.parentID), title: str(x.title), dir, running: active.has(x.id),
                         failed: x.outcome === "failed", at: Math.max(ms(t.updated, 0), ms(t.busy, 0), ms(t.idle, 0), ms(t.created, 0)) || now });
    }
    for (const w of snap.waiting) if (this.s.has(w.sessionID)) this.waits.set(w.id, w.sessionID);
  }
  // Applies one event. "unknown": it names a session the tracker has not seen (a snapshot fills it in); "changed" or
  // "same" otherwise.
  apply(ev: OcEvent, now: number): "changed" | "same" | "unknown" {
    const d = ev.data ?? {}, at = ms(ev.created, now), sid = str(d.sessionID);
    const known = (id: string) => this.s.get(id);
    switch (ev.type) {
      case "session.created": {
        const loc = d.location as { directory?: unknown } | undefined, dir = str(loc?.directory);
        if (!sid || this.ignore(dir)) return "same";
        this.s.set(sid, { id: sid, parent: str(d.parentID), title: str(d.title), dir, running: false, failed: false, at });
        return "changed";
      }
      case "session.renamed": { const x = known(sid); if (!x) return "unknown"; x.title = str(d.title); return "changed"; }
      case "session.execution.started": return this.run(sid, true, false, at);
      case "session.execution.succeeded": case "session.execution.interrupted": case "session.idle": return this.run(sid, false, false, at);
      case "session.execution.failed": return this.run(sid, false, true, at);
      case "session.status": {
        const type = str((d.status as { type?: unknown } | undefined)?.type);
        return this.run(sid, type === "busy" || type === "retry", false, at);
      }
      case "session.deleted": case "session.archived": {        // with its subagents' sessions, as OpenCode deletes them
        if (!this.s.has(sid)) return "same";
        const gone = new Set([sid]);
        for (let grew = true; grew;) { grew = false; for (const x of this.s.values()) if (!gone.has(x.id) && gone.has(x.parent)) { gone.add(x.id); grew = true; } }
        for (const id of gone) this.s.delete(id);
        for (const [w, s] of this.waits) if (gone.has(s)) this.waits.delete(w);
        return "changed";
      }
      case "permission.asked": { if (!known(sid)) return "unknown"; this.waits.set(str(d.id), sid); known(sid)!.at = at; return "changed"; }
      case "form.created": {
        const f = (d.form ?? {}) as { id?: unknown; sessionID?: unknown }, fs = str(f.sessionID);
        if (!known(fs)) return "unknown";
        this.waits.set(str(f.id), fs); known(fs)!.at = at; return "changed";
      }
      case "permission.replied": case "form.replied": case "form.cancelled": {
        const id = ev.type === "permission.replied" ? str(d.requestID) : str(d.id);
        if (!this.waits.delete(id)) return "same";
        const x = known(sid); if (x) x.at = at;
        return "changed";
      }
      default: return "same";
    }
  }
  private run(sid: string, running: boolean, failed: boolean, at: number): "changed" | "same" | "unknown" {
    const x = this.s.get(sid);
    if (!x) return sid ? "unknown" : "same";
    if (x.running === running && x.failed === failed) return "same";
    x.running = running; x.failed = failed; x.at = at;
    return "changed";
  }

  // One row per top-level session: a subagent's session counts for the session that started it. Waiting first, then
  // working, then done (newest first); done ones only for keepDoneMs.
  rows(now: number, keepDoneMs: number): Row[] {
    const root = (x: S) => { let r = x; for (let i = 0; i < 16 && r.parent && this.s.has(r.parent); i++) r = this.s.get(r.parent)!; return r; };
    const agg = new Map<string, { r: S; running: boolean; waiting: boolean; failed: boolean; at: number }>();
    for (const x of this.s.values()) {
      const r = root(x);
      if (r.parent) continue;                                   // a subagent's session whose parent is not known here
      const a = agg.get(r.id) ?? { r, running: false, waiting: false, failed: r.failed, at: 0 };
      a.running ||= x.running; a.at = Math.max(a.at, x.at);
      agg.set(r.id, a);
    }
    for (const sid of this.waits.values()) { const x = this.s.get(sid), a = x && agg.get(root(x).id); if (a) a.waiting = true; }
    const order: Record<State, number> = { waiting: 0, working: 1, done: 2 };
    return [...agg.values()]
      .map(a => ({ id: a.r.id, project: projectName(a.r.dir), title: a.r.title, state: (a.waiting ? "waiting" : a.running ? "working" : "done") as State, since: a.at, failed: a.failed && !a.running }))
      .filter(r => r.state !== "done" || now - r.since <= keepDoneMs)
      .sort((a, b) => order[a.state] - order[b.state] || b.since - a.since);
  }
}

export function projectName(dir: string): string { return basename(dir.replace(/[/\\]+$/, "")) || dir; }
// "<1m", "4m", "2h", "3d".
export function age(msAgo: number): string {
  const m = Math.floor(Math.max(0, msAgo) / 60_000);
  return m < 1 ? "<1m" : m < 60 ? `${m}m` : m < 48 * 60 ? `${Math.floor(m / 60)}h` : `${Math.floor(m / 1440)}d`;
}

const WORDS = { de: { title: "OpenCode", none: "Nichts läuft gerade", more: (n: number) => `und ${n} weitere` },
                en: { title: "OpenCode", none: "Nothing running", more: (n: number) => `and ${n} more` } };
// The screen for these rows: a row per session (dot: waiting warn, working on, done off; the value is how long it has
// been in that state), "nothing running" when there are none. Texts go through screenText, so a title in any script
// shows as far as the fonts can.
export function monitorScreen(rows: Row[], now: number, lang: "de" | "en"): Screen {
  const W = WORDS[lang], max = LIMITS.items;
  const shown = rows.length > max ? rows.slice(0, max - 1) : rows;
  const items: Item[] = shown.map(r => ({ type: "row", dot: r.state === "waiting" ? "warn" : r.state === "working" ? "on" : "off",
    text: screenText(r.title ? `${r.project}: ${r.title}` : r.project, LIMITS.text), value: r.failed ? "!" : age(now - r.since) }));
  if (rows.length > shown.length) items.push({ type: "text", text: W.more(rows.length - shown.length) });
  if (!items.length) items.push({ type: "text", text: W.none });
  return { id: "agents", title: W.title, items, buttons: [] };
}

// ---- talking to OpenCode's background service -----------------------------------------------------------------------
export function defaultServiceFile(env = process.env): string {
  return join(env.XDG_STATE_HOME || join(homedir(), ".local", "state"), "opencode", "service.json");
}
// The registration, if it names a loopback URL (the password must never leave the Mac).
export function readRegistration(file: string): Registration | null {
  try {
    const j = JSON.parse(readFileSync(file, "utf8")) as Record<string, unknown>;
    if (typeof j.url !== "string") return null;
    const u = new URL(j.url);
    if (!/^https?:$/.test(u.protocol) || !["127.0.0.1", "localhost", "[::1]"].includes(u.hostname)) return null;
    return { url: u.origin, ...(typeof j.password === "string" ? { password: j.password } : {}), ...(typeof j.pid === "number" ? { pid: j.pid } : {}) };
  } catch { return null; }
}
// Whether a session directory is the relay's own (its data directory, the devices' agent workspace).
export function relayDirs(dirs: string[]): (dir: string) => boolean {
  return dir => !!dir && dirs.some(base => { const r = relative(base, dir); return r === "" || (!r.startsWith("..") && !isAbsolute(r)); });
}

export const EVENT_TYPES = ["session.created", "session.renamed", "session.execution.started", "session.execution.succeeded",
  "session.execution.failed", "session.execution.interrupted", "session.status", "session.idle", "session.deleted", "session.archived",
  "permission.asked", "permission.replied", "form.created", "form.replied", "form.cancelled"];

export type MonitorDeps = {
  serviceFile: string; keepDoneMinutes: number; lang: "de" | "en";
  ignore(dir: string): boolean;
  show(screen: Screen | null): void;          // null: no service, the screen goes away
  log(ev: object): void;
  fetch?: typeof fetch;
  retryMs?: number; resyncMs?: number;        // tests make these short
};

export class AgentMonitor {
  private d: MonitorDeps;
  private tracker: SessionTracker;
  private stopped = false;
  private abort: AbortController | null = null;
  private timers = new Set<ReturnType<typeof setTimeout>>();
  private resyncing: Promise<void> | null = null;
  private reg: Registration | null = null;
  private connected = false;
  private lastShown = 0;
  constructor(d: MonitorDeps) { this.d = d; this.tracker = new SessionTracker(d.ignore); }
  private get f() { return this.d.fetch ?? fetch; }

  start() { void this.loop(); }
  stop() { this.stopped = true; this.abort?.abort(); for (const t of this.timers) clearTimeout(t); this.timers.clear(); }

  private sleep(msWait: number) { return new Promise<void>(res => { const t = setTimeout(() => { this.timers.delete(t); res(); }, msWait); this.timers.add(t); }); }
  private headers(): Record<string, string> {
    const r = this.reg!;
    return r.password !== undefined ? { authorization: "Basic " + Buffer.from(`opencode:${r.password}`).toString("base64") } : {};
  }
  private async get<T>(path: string, signal: AbortSignal): Promise<T> {
    const res = await this.f(new URL(path, this.reg!.url), { headers: this.headers(), signal: AbortSignal.any([signal, AbortSignal.timeout(5000)]) });
    if (!res.ok) throw new Error(`http ${res.status}`);
    return await res.json() as T;
  }

  private async loop() {
    while (!this.stopped) {
      this.abort = new AbortController();
      const sig = this.abort.signal;
      try {
        this.reg = readRegistration(this.d.serviceFile);
        if (!this.reg) throw new Error("no service");
        const info = await this.get<{ pid?: number }>("/api/info", sig);
        if (this.reg.pid !== undefined && info.pid !== this.reg.pid) throw new Error("stale registration");
        await this.snapshot(sig);
        if (!this.connected) { this.connected = true; this.d.log({ ev: "agent_monitor", state: "connected" }); }
        await this.follow(sig);                               // returns when the stream ends
      } catch (e) {
        if (this.stopped) return;
        if (this.connected) { this.connected = false; this.d.log({ ev: "agent_monitor", state: "disconnected", why: (e as Error).message.slice(0, 40) }); }
        this.d.show(null);
      } finally { this.abort.abort(); }
      if (!this.stopped) await this.sleep(this.d.retryMs ?? 30_000);
    }
  }

  private async snapshot(sig: AbortSignal) {
    const [list, active] = await Promise.all([
      this.get<{ data?: OcSession[] }>("/api/session?limit=100&order=desc&archived=false", sig),
      this.get<{ data?: Record<string, unknown> }>("/api/session/active", sig),
    ]);
    const running = Object.keys(active.data ?? {});
    const waiting: Snapshot["waiting"] = [];
    await Promise.all(running.map(async id => {
      const e = encodeURIComponent(id);
      for (const kind of ["permission", "form"]) {
        try {
          const r = await this.get<{ data?: { id?: string }[] }>(`/api/session/${e}/${kind}`, sig);
          for (const x of r.data ?? []) if (typeof x.id === "string") waiting.push({ sessionID: id, id: x.id });
        } catch { /* an older service without forms: nothing waits there */ }
      }
    }));
    this.tracker.seed({ sessions: Array.isArray(list.data) ? list.data : [], active: running, waiting }, Date.now());
    this.publish();
  }
  private resync(sig: AbortSignal) {
    this.resyncing ??= this.snapshot(sig).catch(() => {}).finally(() => { this.resyncing = null; });
    return this.resyncing;
  }
  private publish() {
    const now = Date.now(), rows = this.tracker.rows(now, this.d.keepDoneMinutes * 60_000);
    this.d.show(monitorScreen(rows, now, this.d.lang));
    if (now - this.lastShown > 10 * 60_000) { this.lastShown = now; this.d.log({ ev: "agent_monitor", sessions: rows.length }); }
  }

  // The event stream: SSE lines "event: <type>" and "data: <json>", a blank line ends an event.
  private async follow(sig: AbortSignal) {
    const url = new URL("/api/event", this.reg!.url);
    for (const t of EVENT_TYPES) url.searchParams.append("types", t);
    const res = await this.f(url, { headers: { ...this.headers(), accept: "text/event-stream" }, signal: sig });
    if (!res.ok || !res.body) throw new Error(`events http ${res.status}`);
    const tick = setInterval(() => { void this.resync(sig); }, this.d.resyncMs ?? 60_000);
    try {
      const reader = res.body.pipeThrough(new TextDecoderStream()).getReader();
      let buf = "", data: string[] = [];
      for (;;) {
        const { value, done } = await reader.read();
        if (done) throw new Error("stream ended");
        buf += value;
        let nl: number;
        while ((nl = buf.indexOf("\n")) >= 0) {
          const line = buf.slice(0, nl).replace(/\r$/, ""); buf = buf.slice(nl + 1);
          if (line.startsWith("data:")) data.push(line.slice(5).trimStart());
          else if (!line && data.length) { this.onEvent(data.join("\n"), sig); data = []; }
        }
      }
    } finally { clearInterval(tick); }
  }
  private onEvent(json: string, sig: AbortSignal) {
    let ev: OcEvent;
    try { ev = JSON.parse(json); if (typeof ev === "string") ev = JSON.parse(ev); } catch { return; }
    if (typeof ev?.type !== "string") return;
    const r = this.tracker.apply(ev, Date.now());
    if (r === "changed") this.publish();
    else if (r === "unknown") void this.resync(sig);
  }
}
