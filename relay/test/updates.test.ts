// Release updates (updates.ts, server.ts POST /update) with a fake GitHub release feed and a throwaway project key.
import { generateKeyPairSync } from "node:crypto";
import { mkdtempSync, readFileSync, rmSync } from "node:fs";
import type http from "node:http";
import type { AddressInfo } from "node:net";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { afterEach, describe, expect, it } from "vitest";
import { defaults } from "../src/config.ts";
import { Firmware } from "../src/firmware.ts";
import { publicKeyRaw, signImage } from "../src/otasign.ts";
import { PROJECT_OTA_PUBKEY } from "../src/projectkey.ts";
import { createServer, type Devices } from "../src/server.ts";
import { MIN_CHECK_GAP_MS, Updates } from "../src/updates.ts";
import { fwImage, S3 } from "./fixtures.ts";

const project = generateKeyPairSync("ed25519").privateKey, stranger = generateKeyPairSync("ed25519").privateKey;
let dirs: string[] = [], srv: http.Server | null = null;
afterEach(async () => {
  if (srv) await new Promise(r => { srv!.closeAllConnections(); srv!.close(r); });
  srv = null;
  for (const d of dirs) rmSync(d, { recursive: true, force: true });
  dirs = [];
});

type Release = { tag_name: string; draft?: boolean; prerelease?: boolean; assets: { name: string; size: number; browser_download_url: string }[] };
// A release with the app image and its signature for each board; sign: the key that signs (another one: a bad signature).
function release(version: string, boards: string[], sign = project, tamper = false) {
  const files = new Map<string, Uint8Array | string>();
  const rel: Release = { tag_name: `v${version}`, assets: [] };
  for (const b of boards) {
    const img = fwImage(b, b.endsWith("mini") ? S3 : undefined);
    const sig = signImage(sign, b, version, img);
    if (tamper) img[5000] ^= 1;
    const name = `openhomehub-${b}-${version}-app`;
    files.set(`${name}.bin`, img); files.set(`${name}.sig`, sig + "\n");
    rel.assets.push({ name: `${name}.bin`, size: img.byteLength, browser_download_url: `https://github.example/dl/${name}.bin` },
                    { name: `${name}.sig`, size: 129, browser_download_url: `https://github.example/dl/${name}.sig` });
  }
  return { rel, files };
}

function setup(o: { devices?: { board: string; fw: string }[]; auto?: boolean; feed?: ReturnType<typeof release> | null; status?: number } = {}) {
  const dir = mkdtempSync(join(tmpdir(), "updates-test-")); dirs.push(dir);
  const urls: string[] = [], logs: Record<string, unknown>[] = [], notices: string[] = [];
  let offers = 0, clock = 1_000_000;
  const feed = { current: o.feed === undefined ? release("0.9.1", ["cube-mini"]) : o.feed };
  const fakeFetch = (async (url: string | URL) => {
    const u = String(url); urls.push(u);
    if (u === "https://api.github.com/repos/example/openhomehub/releases/latest")
      return feed.current ? new Response(JSON.stringify(feed.current.rel), { status: o.status ?? 200 }) : new Response("{}", { status: 404 });
    const f = feed.current?.files.get(u.split("/").pop()!);
    return f === undefined ? new Response("", { status: 404 }) : new Response(f, { status: 200 });
  }) as typeof fetch;
  const firmware = new Firmware(join(dir, "fw")), available = new Firmware(join(dir, "fw", "available"));
  const u = new Updates({
    repo: "example/openhomehub", key: publicKeyRaw(project), firmware, available, auto: o.auto ?? false,
    devices: () => o.devices ?? [{ board: "cube-mini", fw: "0.9.0" }],
    notify: (board, version) => notices.push(`${board} ${version}`), offer: () => { offers++; },
    log: e => logs.push(e as Record<string, unknown>), fetch: fakeFetch, now: () => clock,
  });
  return { u, firmware, available, urls, logs, notices, feed, offers: () => offers, later: (ms: number) => { clock += ms; } };
}

describe("release updates", () => {
  it("a newer release: verified, kept for the owner with a card, offered only once the owner agrees", async () => {
    const t = setup();
    expect(await t.u.check()).toEqual([{ board: "cube-mini", version: "0.9.1", size: 70_000 }]);
    expect(t.notices).toEqual(["cube-mini 0.9.1"]);
    expect(t.firmware.meta("cube-mini")).toBeNull();                         // not offered yet: the owner has not agreed
    expect(t.offers()).toBe(0);
    expect(t.u.install()).toEqual([{ board: "cube-mini", version: "0.9.1", size: 70_000 }]);
    expect(t.firmware.meta("cube-mini")).toMatchObject({ version: "0.9.1", sig: expect.stringMatching(/^[0-9a-f]{128}$/) });
    expect(t.offers()).toBe(1);
    expect(t.u.waiting()).toEqual([]);
    expect(t.urls[0]).toBe("https://api.github.com/repos/example/openhomehub/releases/latest");
    expect(t.logs.map(l => l.ev)).toEqual(["update_available", "update_installing"]);
  });

  it("with updates.auto it installs at once, without a card", async () => {
    const t = setup({ auto: true });
    await t.u.check();
    expect(t.firmware.meta("cube-mini")?.version).toBe("0.9.1");
    expect(t.offers()).toBe(1);
    expect(t.notices).toEqual([]);
  });

  it("the same or an older version is ignored, and nothing is downloaded", async () => {
    for (const fw of ["0.9.1", "0.9.2", "1.0"]) {
      const t = setup({ devices: [{ board: "cube-mini", fw }] });
      expect(await t.u.check()).toEqual([]);
      expect(t.urls).toHaveLength(1);                                       // only the release list
      expect(t.notices).toEqual([]);
    }
    const t = setup();                                                      // the relay already offers a newer image
    t.firmware.put("cube-mini", "0.9.5", fwImage("cube-mini", S3), "ab".repeat(64));
    expect(await t.u.check()).toEqual([]);
    expect(t.urls).toHaveLength(1);
  });

  it("offers a signed release to a device running a preview of the same version", async () => {
    const t = setup({ devices: [{ board: "cube-mini", fw: "0.9.1-dev.96bb1ca" }] });
    await t.u.check();
    expect(t.notices).toEqual(["cube-mini 0.9.1"]);
  });

  it("never stores previews or oversized version numbers as releases", () => {
    const t = setup();
    for (const version of ["0.9.1-dev.96bb1ca", "4294967296.0"])
      expect(t.firmware.put("cube-mini", version, fwImage("cube-mini", S3), "ab".repeat(64)).ok).toBe(false);
    expect(t.firmware.meta("cube-mini")).toBeNull();
  });

  it("refuses an image with a bad signature: another key, or a changed image", async () => {
    for (const feed of [release("0.9.1", ["cube-mini"], stranger), release("0.9.1", ["cube-mini"], project, true)]) {
      const t = setup({ feed });
      expect(await t.u.check()).toEqual([]);
      expect(t.logs).toContainEqual({ ev: "update_refused", board: "cube-mini", version: "0.9.1", why: "signature" });
      expect(t.notices).toEqual([]);
      expect(t.u.install()).toEqual([]);
      expect(t.firmware.meta("cube-mini")).toBeNull();
    }
  });

  it("ignores drafts, pre-releases, odd tags and missing images; checks each board its devices run", async () => {
    for (const patch of [{ draft: true }, { prerelease: true }, { tag_name: "nightly" }]) {
      const feed = release("0.9.1", ["cube-mini"]);
      Object.assign(feed.rel, patch);
      const t = setup({ feed });
      expect(await t.u.check()).toEqual([]);
      expect(t.urls).toHaveLength(1);
    }
    const t = setup({ devices: [{ board: "cube-mini", fw: "0.9.0" }, { board: "orb", fw: "0.9.0" }] });
    expect(await t.u.check()).toEqual([{ board: "cube-mini", version: "0.9.1", size: 70_000 }]);   // no orb image in it
    expect(t.logs).toContainEqual({ ev: "update_refused", board: "orb", version: "0.9.1", why: "no_image" });
  });

  it("asks GitHub at most once per MIN_CHECK_GAP_MS, without a token or anything about the household", async () => {
    const t = setup({ feed: null });
    await t.u.check(); await t.u.check();
    expect(t.urls).toHaveLength(1);
    t.later(MIN_CHECK_GAP_MS);
    await t.u.check();
    expect(t.urls).toHaveLength(2);
    expect(t.logs[0]).toEqual({ ev: "update_check", result: "http", status: 404 });
  });

  it("POST /update: the owner's agreement, from 127.0.0.1 with the control token", async () => {
    const t = setup();
    const dir = mkdtempSync(join(tmpdir(), "updates-srv-")); dirs.push(dir);
    const devices: Devices = { attach: () => {}, offerFirmware: () => {}, reports: () => [] };
    srv = createServer(defaults(dir), devices, t.firmware, () => {},
      { pairing: {} as never, identity: {} as never, controlToken: "control-token-0123456789", unpair: async () => false, updates: t.u });
    await new Promise<void>(r => srv!.listen(0, "127.0.0.1", r));
    const port = (srv.address() as AddressInfo).port;
    const post = (body: object, token = "control-token-0123456789") => fetch(`http://127.0.0.1:${port}/update`, { method: "POST",
      body: JSON.stringify(body), headers: { authorization: `Bearer ${token}` } }).then(async r => ({ status: r.status, out: await r.json().catch(() => null) }));
    expect((await post({}, "wrong-token-0123456789")).status).toBe(401);
    expect((await post({ check: true })).out).toEqual({ ok: true, waiting: [{ board: "cube-mini", version: "0.9.1", size: 70_000 }] });
    expect(t.firmware.meta("cube-mini")).toBeNull();
    expect((await post({ install: true })).out).toEqual({ ok: true, installed: [{ board: "cube-mini", version: "0.9.1", size: 70_000 }] });
    expect(t.firmware.meta("cube-mini")?.version).toBe("0.9.1");
  });

  it("the relay's project key is the firmware's (ota_project_pubkey.h)", () => {
    const h = readFileSync(join(import.meta.dirname, "../../firmware/openhomehub/ota_project_pubkey.h"), "utf8");
    const bytes = Buffer.from([...h.matchAll(/0x([0-9a-f]{2})/gi)].map(m => parseInt(m[1], 16)));
    expect(bytes.length).toBe(32);
    expect(PROJECT_OTA_PUBKEY).toBe(bytes.every(b => b === 0) ? "" : bytes.toString("hex"));
  });
});
