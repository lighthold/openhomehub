// The relay's HTTP side on the LAN: the device's WebSocket and the firmware routes.
//   GET  /health                          "ok"
//   GET  /ws                              WebSocket upgrade, device token as "Authorization: Bearer <token>" (device.ts
//                                         has the protocol)
//   POST /fw?board=<board>                bearer otaToken, headers x-fw-version and x-fw-sig (the image's ed25519
//                                         signature, ota_push.sh): store a firmware image for that board
//   GET  /fw?board=<board>                bearer otaToken: what is stored and what each device reported
//   GET  /fw/bin?board=<board>            bearer device token: the image (the device downloads it while idle), with
//                                         x-fw-version and x-fw-sig, which the device checks before it boots it
//   GET  /ww/bin?id=<model id>            bearer device token: a wake-word model that device was told to hold
//                                         ({"ww":...}, bots.ts), with x-ww-sig, which the device checks before it loads it
//   POST /ww/clip?kind=wake|near&bot=<agent>  bearer device token, body 0.5-4 s of PCM16 16 kHz mono: a recording of a
//                                         real wake or a near miss, only when the relay said "clips":true (wakeclips.ts);
//                                         204 stored, 403 personal samples are off
//   GET/PUT/DELETE /api/screens[/<id>]    bearer screens.apiKey: the owner's extra screens (screenapi.ts)
//   GET  /id?n=<32 hex>&at=<host:port>    no token: the relay's ed25519 signature over its identity message, only for the
//                                         address the request came in on (pairing.ts); a paired device asks before it
//                                         sends its token
//   GET  /pair                            WebSocket upgrade without a token: pairing only (pairing.ts)
//   POST /pair, /unpair, /update          from 127.0.0.1 only, bearer control token (<data dir>/control.token, written at
//                                         start, mode 600): the owner's pair and update scripts (scripts/pair.ts,
//                                         scripts/update.ts; release updates in updates.ts)
// No board means orb. Firmware 0.6 and older sends the device token as ?token=<token> instead: still accepted for now,
// logged as token_in_query (deprecated). Request URLs are never logged.
import http from "node:http";
import { WebSocketServer } from "ws";
import type { WebSocket } from "ws";
import { devicesOf, type Config } from "./config.ts";
import { answerId, endpoint, type Identity, type PairRequest, type Pairing } from "./pairing.ts";
import type { Available } from "./updates.ts";
import { FW_MAX, type Firmware } from "./firmware.ts";
import { bearer, DEFAULT_BOARD, deviceTokenOk, safeEqual } from "./logic.ts";
import { screenApi, type ScreenApiHost } from "./screenapi.ts";
import { CLIP_MAX_BYTES } from "./wakeclips.ts";

const WS_MAX = 2 * 1024 * 1024;   // a camera picture is up to 900 KB (firmware camera_p4.cpp JPEG_MAX)

// The devices behind the server (household.ts): the token picks the device's session.
export type Devices = {
  attach(ws: WebSocket, token: string): void;
  offerFirmware(): void;
  reports(): { id: string; name: string; room: string; online: boolean; fw: string | null; board: string | null; cam: boolean | null }[];
  wakeModel?(token: string, id: string): { bytes: Uint8Array; sig: string } | null;
  wakeClip?(token: string, kind: string, bot: string, pcm: Uint8Array): number;
  screenApi?(): ScreenApiHost;
};

// Pairing (pairing.ts): absent in tests that do not need it. control: the token the pair script presents; unpair
// removes a device (household.ts and configfile.ts).
// updates: release updates (updates.ts) for POST /update, the same Mac-only control route.
export type PairingSide = { pairing: Pairing; identity: Identity; controlToken: string; unpair(id: string): Promise<boolean>; updates?: UpdateSide };
export type UpdateSide = { waiting(): Available[]; check(): Promise<Available[]>; install(boards?: string[]): Available[] };

const loopback = (a: string | undefined) => a === "127.0.0.1" || a === "::1" || a === "::ffff:127.0.0.1";
const CONTROL_MAX = 4096;

export function createServer(cfg: Config, devices: Devices, firmware: Firmware, log: (ev: object) => void, pair?: PairingSide): http.Server {
  const wss = new WebSocketServer({ noServer: true, maxPayload: WS_MAX, perMessageDeflate: false });
  const pairWss = new WebSocketServer({ noServer: true, maxPayload: 1024, perMessageDeflate: false });
  const reply = (res: http.ServerResponse, code: number, body: string | object, headers: http.OutgoingHttpHeaders = {}) => {
    const json = typeof body !== "string";
    res.writeHead(code, { "content-type": json ? "application/json" : "text/plain", ...headers }).end(json ? JSON.stringify(body) : body);
  };
  // Every device's token (devices and deviceTokens), read each time: pairing adds devices while the relay runs.
  const tokensNow = () => devicesOf(cfg).map(d => d.token).filter(Boolean);
  const otaOk = (req: http.IncomingMessage) => !!cfg.otaToken && safeEqual(bearer(req.headers.authorization), cfg.otaToken);
  // The device token: the Authorization header, else (older firmware, deprecated) the query string.
  const deviceToken = (req: http.IncomingMessage, url: URL, route: string): string => {
    const h = bearer(req.headers.authorization);
    if (h) return h;
    const q = url.searchParams.get("token") ?? "";
    if (q && deviceTokenOk(tokensNow(), q)) log({ ev: "token_in_query", route, deprecated: true });
    return q;
  };

  const server = http.createServer((req, res) => {
    const url = new URL(req.url ?? "/", "http://relay");
    const board = url.searchParams.get("board") || DEFAULT_BOARD;
    if (url.pathname === "/health") return reply(res, 200, "ok");
    if (url.pathname === "/id" && pair) {
      const sig = answerId(pair.identity, url.searchParams.get("n") ?? "", url.searchParams.get("at") ?? "", endpoint(req.socket.localAddress, req.socket.localPort));
      if (!sig) { log({ ev: "id_refused" }); return reply(res, 403, "not this relay's address"); }
      return reply(res, 200, { sig });
    }
    if ((url.pathname === "/pair" || url.pathname === "/unpair" || url.pathname === "/update") && req.method === "POST" && pair) {
      if (!loopback(req.socket.remoteAddress) || !safeEqual(bearer(req.headers.authorization), pair.controlToken)) return reply(res, 401, "unauthorized");
      const parts: Buffer[] = []; let n = 0;
      req.on("data", (c: Buffer) => { n += c.length; if (n > CONTROL_MAX) { reply(res, 413, "too large"); req.destroy(); } else parts.push(c); });
      req.on("end", () => {
        if (res.headersSent) return;
        let body: Record<string, unknown>;
        try { body = JSON.parse(Buffer.concat(parts).toString("utf8")); } catch { return reply(res, 400, { ok: false, code: "bad_request", message: "not JSON" }); }
        const str = (v: unknown) => (typeof v === "string" ? v : "");
        if (url.pathname === "/update") {                                   // npm run update: the owner's agreement
          const up = pair.updates;
          if (!up) return reply(res, 404, { ok: false, code: "off", message: "release updates are off (updates.check, or no project key in this relay)" });
          if (body.install === true) return reply(res, 200, { ok: true, installed: up.install() });
          if (body.check === true) { void up.check().then(w => reply(res, 200, { ok: true, waiting: w })); return; }
          return reply(res, 200, { ok: true, waiting: up.waiting() });
        }
        if (url.pathname === "/unpair") {
          void pair.unpair(str(body.id)).then(ok => reply(res, ok ? 200 : 404, ok ? { ok } : { ok, code: "unknown", message: "no paired device has that id" }),
                                              e => reply(res, 500, { ok: false, code: "error", message: (e as Error).message }));
          return;
        }
        const r: PairRequest = { code: str(body.code), name: str(body.name), room: str(body.room), ota: str(body.ota) };
        void pair.pairing.confirm(r).then(out => reply(res, out.ok ? 200 : out.code === "bad_request" ? 400 : 409, out));
      });
      return;
    }
    if (url.pathname === "/ws") return reply(res, 426, "expected websocket");
    if (url.pathname === "/fw" && req.method === "POST") {
      if (!otaOk(req)) return reply(res, 401, "unauthorized");
      if (Number(req.headers["content-length"] || 0) > FW_MAX) return reply(res, 413, "too large");
      const parts: Buffer[] = []; let n = 0;
      req.on("data", (c: Buffer) => { n += c.length; if (n > FW_MAX) { reply(res, 413, "too large"); req.destroy(); } else parts.push(c); });
      req.on("end", () => {
        if (res.headersSent) return;
        const r = firmware.put(board, String(req.headers["x-fw-version"] ?? "").trim(), Buffer.concat(parts), String(req.headers["x-fw-sig"] ?? "").trim().toLowerCase());
        if (!r.ok) return reply(res, 400, r.error);
        log({ ev: "fw_stored", board, version: r.meta.version, size: r.meta.size });
        devices.offerFirmware();                                          // devices online: they update as soon as they're idle
        reply(res, 200, r.meta);
      });
      return;
    }
    if (url.pathname === "/fw") {
      if (!otaOk(req)) return reply(res, 401, "unauthorized");
      // device_*: the first device with this board (else the first device), as before; devices: all of them.
      const all = devices.reports(), d = all.find(x => x.board === board) ?? all[0];
      return reply(res, 200, { board, stored: firmware.meta(board), device_fw: d?.fw ?? null, device_board: d?.board ?? null, device_cam: d?.cam ?? null, devices: all });
    }
    if (url.pathname === "/fw/bin") {
      if (!deviceTokenOk(tokensNow(), deviceToken(req, url, "fw_bin"))) return reply(res, 401, "unauthorized");
      const img = firmware.image(board), meta = firmware.meta(board);
      if (!img || !meta) return reply(res, 404, "no firmware");
      log({ ev: "fw_download", board, version: meta.version, signed: !!meta.sig });
      res.writeHead(200, { "content-type": "application/octet-stream", "content-length": img.byteLength, "x-fw-version": meta.version,
                           ...(meta.sig ? { "x-fw-sig": meta.sig } : {}) }).end(img);
      return;
    }
    if (url.pathname === "/ww/bin") {
      const token = bearer(req.headers.authorization);
      if (!deviceTokenOk(tokensNow(), token)) return reply(res, 401, "unauthorized");
      const id = url.searchParams.get("id") ?? "";
      const m = /^[0-9a-f]{16}$/.test(id) ? devices.wakeModel?.(token, id) : null;
      if (!m) return reply(res, 404, "no such model");
      log({ ev: "ww_download", bytes: m.bytes.byteLength });
      res.writeHead(200, { "content-type": "application/octet-stream", "content-length": m.bytes.byteLength, "x-ww-sig": m.sig }).end(m.bytes);
      return;
    }
    if (url.pathname === "/ww/clip" && req.method === "POST") {
      const token = bearer(req.headers.authorization);
      if (!deviceTokenOk(tokensNow(), token)) return reply(res, 401, "unauthorized");
      if (Number(req.headers["content-length"] || 0) > CLIP_MAX_BYTES) return reply(res, 413, "too large");
      const parts: Buffer[] = []; let n = 0;
      req.on("data", (c: Buffer) => { n += c.length; if (n > CLIP_MAX_BYTES) { reply(res, 413, "too large"); req.destroy(); } else parts.push(c); });
      req.on("end", () => {
        if (res.headersSent) return;
        const code = devices.wakeClip?.(token, url.searchParams.get("kind") ?? "", url.searchParams.get("bot") ?? "", Buffer.concat(parts)) ?? 403;
        if (code === 204) { res.writeHead(204).end(); return; }
        reply(res, code, ({ 400: "bad clip", 401: "unauthorized", 403: "personal samples are off", 404: "no such bot here" } as Record<number, string>)[code] ?? "error");
      });
      return;
    }
    if (screenApi(req, res, url, cfg.screens.apiKey, devices.screenApi?.(), log)) return;
    reply(res, 404, "not found");
  });

  server.on("upgrade", (req, socket, head) => {
    const url = new URL(req.url ?? "/", "http://relay");
    const refuse = (code: number, text: string) => { socket.end(`HTTP/1.1 ${code} ${text}\r\nConnection: close\r\nContent-Length: 0\r\n\r\n`); };
    if (url.pathname === "/pair" && pair) {                              // no token: the pairing exchange and nothing else
      const ip = req.socket.remoteAddress ?? "", at = endpoint(req.socket.localAddress, req.socket.localPort);
      pairWss.handleUpgrade(req, socket, head, ws => pair.pairing.attach(ws, ip, at));
      return;
    }
    if (url.pathname !== "/ws") return refuse(404, "Not Found");
    const token = deviceToken(req, url, "ws");
    if (!deviceTokenOk(tokensNow(), token)) { log({ ev: "ws_unauthorized" }); return refuse(401, "Unauthorized"); }
    wss.handleUpgrade(req, socket, head, ws => devices.attach(ws, token));
  });
  return server;
}
