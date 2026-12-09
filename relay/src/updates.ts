// Release updates for the devices: the relay looks at the project's latest GitHub release (updates.repo) every
// CHECK_EVERY_MS, downloads the app image of each board its devices run when the release is newer than what they and
// the relay have, and checks the project's signature itself (projectkey.ts; release.yml signs with the OTA_PROJECT_KEY
// secret). A verified image waits in <data>/firmware/available; the devices of that board get a notice card, and the
// image goes to the devices only after the owner agrees: `npm run update -- --install` on the Mac (POST /update with
// the control token, server.ts), or updates.auto. Agreed, it is stored like an ota_push.sh upload (firmware.ts) and
// offered through the existing OTA path; a generic (installer) image checks the project signature again before it boots
// it (firmware ota_sig.h, trust.cpp), a self-built one takes only its owner's key and refuses it.
// Never a downgrade: a release not newer than the image the relay already offers for that board, or than every
// device of that board runs, is ignored, and the device refuses a project-signed image that is not newer.
// The request is a plain unauthenticated GET of the public API (no token, nothing about the household; GitHub allows
// 60 an hour per address, this makes 4 a day and at most one per MIN_CHECK_GAP_MS on request).
import { verifyImage } from "./otasign.ts";
import { Firmware, FW_MAX } from "./firmware.ts";
import { newer } from "./logic.ts";

export const CHECK_EVERY_MS = 6 * 3600_000, FIRST_CHECK_MS = 60_000, MIN_CHECK_GAP_MS = 10 * 60_000;
const VERSION = /^\d+(\.\d+){0,3}$/;

export type Available = { board: string; version: string; size: number };
export type UpdateDeps = {
  repo: string;                                   // "owner/name" on GitHub
  key: Uint8Array | null;                         // the project's public key; null: no checks at all
  firmware: Firmware;                             // what the relay offers its devices
  available: Firmware;                            // verified release images waiting for the owner
  devices(): { board: string; fw: string }[];     // the household's devices that said hello
  auto: boolean;                                  // updates.auto: install without asking
  notify(board: string, version: string): void;   // a card on that board's devices that run an older version
  offer(): void;                                  // offer stored images to the devices (DeviceSession.offerFirmware)
  log(ev: object): void;
  fetch?: typeof fetch;
  now?(): number;
};

export class Updates {
  private d: UpdateDeps;
  private timers: ReturnType<typeof setTimeout>[] = [];
  private lastCheck = -Infinity;
  private checking: Promise<Available[]> | null = null;
  constructor(d: UpdateDeps) { this.d = d; }
  private now() { return this.d.now?.() ?? Date.now(); }

  start() {
    if (!this.d.key) { this.d.log({ ev: "updates_off", why: "no_project_key" }); return; }
    const first = setTimeout(() => void this.check(), FIRST_CHECK_MS), every = setInterval(() => void this.check(), CHECK_EVERY_MS);
    first.unref?.(); every.unref?.();
    this.timers.push(first, every);
  }
  stop() { for (const t of this.timers) clearTimeout(t); this.timers = []; }

  // The images waiting for the owner (newest per board).
  waiting(): Available[] {
    const out: Available[] = [];
    for (const board of new Set(this.d.devices().map(x => x.board))) {
      const m = this.d.available.meta(board);
      if (m && this.d.available.image(board)) out.push({ board, version: m.version, size: m.size });
    }
    return out;
  }

  // Looks at the latest release now (at most once per MIN_CHECK_GAP_MS). Returns what waits for the owner afterwards.
  check(): Promise<Available[]> {
    if (this.checking) return this.checking;
    if (!this.d.key || this.now() - this.lastCheck < MIN_CHECK_GAP_MS) return Promise.resolve(this.waiting());
    this.lastCheck = this.now();
    this.checking = this.run().finally(() => { this.checking = null; });
    return this.checking;
  }

  private async run(): Promise<Available[]> {
    const f = this.d.fetch ?? fetch, log = this.d.log, key = this.d.key!;
    const get = (url: string, accept: string) => f(url, { headers: { accept, "user-agent": "openhomehub-relay" }, signal: AbortSignal.timeout(60_000) });
    let rel: { tag_name?: unknown; draft?: unknown; prerelease?: unknown; assets?: unknown };
    try {
      const r = await get(`https://api.github.com/repos/${this.d.repo}/releases/latest`, "application/vnd.github+json");
      if (!r.ok) { log({ ev: "update_check", result: "http", status: r.status }); return this.waiting(); }
      rel = await r.json() as typeof rel;
    } catch (e) { log({ ev: "update_check", result: "error", error: (e as Error).message }); return this.waiting(); }
    const version = String(rel.tag_name ?? "").replace(/^v/, "");
    if (!VERSION.test(version) || rel.draft === true || rel.prerelease === true) {
      log({ ev: "update_check", result: "no_release" });
      return this.waiting();
    }
    const assets = Array.isArray(rel.assets) ? rel.assets as { name?: unknown; size?: unknown; browser_download_url?: unknown }[] : [];
    const asset = (name: string) => assets.find(a => a.name === name && typeof a.browser_download_url === "string"
      && /^https:\/\//.test(a.browser_download_url));
    const devices = this.d.devices();
    for (const board of new Set(devices.map(x => x.board))) {
      const offered = this.d.firmware.meta(board)?.version, waiting = this.d.available.meta(board)?.version;
      // Not newer than what the relay offers, or than every device of this board runs: a downgrade or nothing new.
      if (offered && !newer(version, offered)) continue;
      if (!devices.some(x => x.board === board && newer(version, x.fw))) continue;
      if (waiting && !newer(version, waiting)) continue;                   // already waiting for the owner
      const name = `openhomehub-${board}-${version}-app`, bin = asset(`${name}.bin`), sigAsset = asset(`${name}.sig`);
      if (!bin || !sigAsset || typeof bin.size !== "number" || bin.size > FW_MAX) { log({ ev: "update_refused", board, version, why: "no_image" }); continue; }
      let img: Uint8Array, sig: string;
      try {
        const [rb, rs] = await Promise.all([get(String(bin.browser_download_url), "application/octet-stream"), get(String(sigAsset.browser_download_url), "application/octet-stream")]);
        if (!rb.ok || !rs.ok) { log({ ev: "update_refused", board, version, why: "download", status: rb.ok ? rs.status : rb.status }); continue; }
        img = new Uint8Array(await rb.arrayBuffer());
        sig = (await rs.text()).trim().toLowerCase();
      } catch (e) { log({ ev: "update_refused", board, version, why: "download", error: (e as Error).message }); continue; }
      if (img.byteLength > FW_MAX || !verifyImage(key, board, version, img, sig)) { log({ ev: "update_refused", board, version, why: "signature" }); continue; }
      const stored = this.d.available.put(board, version, img, sig);
      if (!stored.ok) { log({ ev: "update_refused", board, version, why: stored.error }); continue; }
      log({ ev: "update_available", board, version, auto: this.d.auto });
      if (this.d.auto) this.install([board]);
      else this.d.notify(board, version);
    }
    return this.waiting();
  }

  // The owner agreed: the waiting images (all, or these boards') become the relay's offer, and devices that are online
  // take them when they are idle, like an ota_push.sh upload.
  install(boards?: string[]): Available[] {
    const done: Available[] = [];
    for (const w of this.waiting()) {
      if (boards && !boards.includes(w.board)) continue;
      const meta = this.d.available.meta(w.board)!, img = this.d.available.image(w.board)!;
      const offered = this.d.firmware.meta(w.board)?.version;
      if (!offered || newer(meta.version, offered)) {
        const r = this.d.firmware.put(w.board, meta.version, img, meta.sig ?? "");
        if (!r.ok) { this.d.log({ ev: "update_refused", board: w.board, version: meta.version, why: r.error }); continue; }
        this.d.log({ ev: "update_installing", board: w.board, version: meta.version });
        done.push(w);
      }
      this.d.available.remove(w.board);
    }
    if (done.length) this.d.offer();
    return done;
  }
}
