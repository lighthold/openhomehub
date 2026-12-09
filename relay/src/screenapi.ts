// The screen API: the owner's scripts (a PV inverter, a heater) put extra screens on the devices over HTTP, on the
// relay's port, with the bearer key screens.apiKey from config.json (empty: the API is off). Bodies are checked once
// here (screens.ts parseScreen) and refused, not cut, when they do not fit.
//   GET    /api/screens                    every screen: id, source and the devices that have it
//   PUT    /api/screens/<id>               JSON {title, items, buttons, devices?, ttlSeconds?}: set or replace it.
//                                          devices: a name, a room, an id or "all", or a list of them (default "all").
//                                          200 {shown, later, full, old}: device names (screens.ts SetResult)
//   DELETE /api/screens/<id>[?device=...]  remove it (from every device, or the ones named); 200 {removed: [...]}
// Answers: 401 no or wrong key, 403 the API is off, 400 a body that does not fit (with the reason), 404 no such device
// or screen, 409 an id the relay keeps for itself ("agents"). Nothing of a screen is logged (screens.ts).
import type http from "node:http";
import { bearer, safeEqual } from "./logic.ts";
import { parseScreen, RESERVED_IDS, type ScreenBoard } from "./screens.ts";

export const SCREEN_BODY_MAX = 16 * 1024;
export type ScreenApiHost = { board: ScreenBoard; match(target: string): string[] };   // device ids a target names

// Handles /api/screens and below; false for any other path.
export function screenApi(req: http.IncomingMessage, res: http.ServerResponse, url: URL, key: string, host: ScreenApiHost | undefined,
                          log: (ev: object) => void): boolean {
  const path = url.pathname;
  if (path !== "/api/screens" && !path.startsWith("/api/screens/")) return false;
  const reply = (code: number, body: object) => { res.writeHead(code, { "content-type": "application/json" }).end(JSON.stringify(body)); };
  if (!key || !host) { reply(403, { error: "the screen API is off: set screens.apiKey in config.json" }); return true; }
  const given = bearer(req.headers.authorization);
  if (!given || !safeEqual(given, key)) { log({ ev: "screen_api_unauthorized" }); reply(401, { error: "unauthorized" }); return true; }
  let id = "";
  try { id = decodeURIComponent(path.slice("/api/screens/".length)); } catch { reply(400, { error: "bad id" }); return true; }
  if (path === "/api/screens") {
    if (req.method !== "GET") { reply(405, { error: "GET /api/screens, PUT or DELETE /api/screens/<id>" }); return true; }
    reply(200, { screens: host.board.list() });
    return true;
  }
  if (RESERVED_IDS.includes(id)) { reply(409, { error: `the id "${id}" belongs to the relay` }); return true; }
  const devicesOf = (v: unknown): { ids: string[]; unknown: string[] } | null => {
    const names = v === undefined || v === null ? ["all"] : typeof v === "string" ? [v] : Array.isArray(v) && v.every(x => typeof x === "string") ? v as string[] : null;
    if (!names) return null;
    const ids = new Set<string>(), unknown: string[] = [];
    for (const n of names) { const hit = host.match(n); if (hit.length) hit.forEach(x => ids.add(x)); else unknown.push(n); }
    return { ids: [...ids], unknown };
  };
  if (req.method === "DELETE") {
    const named = url.searchParams.getAll("device");
    const d = devicesOf(named.length ? named : undefined)!;
    const removed = host.board.remove(d.ids, id);
    reply(removed.length ? 200 : 404, removed.length ? { removed } : { error: "no such screen there" });
    return true;
  }
  if (req.method !== "PUT") { reply(405, { error: "PUT or DELETE" }); return true; }
  if (Number(req.headers["content-length"] || 0) > SCREEN_BODY_MAX) { reply(413, { error: "too large" }); req.resume(); return true; }
  const parts: Buffer[] = []; let n = 0;
  req.on("data", (c: Buffer) => { n += c.length; if (n > SCREEN_BODY_MAX) { reply(413, { error: "too large" }); req.destroy(); } else parts.push(c); });
  req.on("end", () => {
    if (res.headersSent) return;
    let body: Record<string, unknown>;
    try { body = JSON.parse(Buffer.concat(parts).toString("utf8")); } catch { return reply(400, { error: "the body must be JSON" }); }
    if (typeof body !== "object" || body === null || Array.isArray(body)) return reply(400, { error: "the body must be a JSON object" });
    const p = parseScreen(id, body);
    if (!p.ok) return reply(400, { error: p.error });
    const ttl = body.ttlSeconds;
    if (ttl !== undefined && !(typeof ttl === "number" && Number.isFinite(ttl) && ttl >= 0 && ttl <= 7 * 86400)) return reply(400, { error: "ttlSeconds must be 0 to 604800" });
    const d = devicesOf(body.devices);
    if (!d) return reply(400, { error: "devices must be a name, a room, an id, \"all\" or a list of them" });
    if (!d.ids.length) return reply(404, { error: "no device matches", unknown: d.unknown });
    const r = host.board.set(d.ids, p.value, "api", typeof ttl === "number" ? ttl : 0);
    reply(200, { ...r, ...(d.unknown.length ? { unknown: d.unknown } : {}) });
  });
  return true;
}
