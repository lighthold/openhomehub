// Signed firmware images (otasign.ts, scripts/ota-sign.ts): the key, the manifest, signing and checking, and the
// signature's way through the relay to the device. The firmware's own check (ota_sig.h) is tested on the host by
// firmware/openhomehub/ota_sig_host/build.sh against signatures from the same script.
import { execFileSync, spawnSync } from "node:child_process";
import { mkdtempSync, readFileSync, rmSync, statSync, writeFileSync } from "node:fs";
import type http from "node:http";
import type { AddressInfo } from "node:net";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { afterEach, describe, expect, it } from "vitest";
import { defaults } from "../src/config.ts";
import { Firmware } from "../src/firmware.ts";
import { loadKey, otaManifest, pubkeyHeader, publicKeyRaw, signImage, verifyImage } from "../src/otasign.ts";
import { createServer } from "../src/server.ts";
import { fwImage } from "./fixtures.ts";

let dirs: string[] = [], srv: http.Server | null = null;
afterEach(async () => {
  if (srv) await new Promise(r => { srv!.closeAllConnections(); srv!.close(r); });
  srv = null;
  for (const d of dirs) rmSync(d, { recursive: true, force: true }); dirs = [];
});
const tmp = () => { const d = mkdtempSync(join(tmpdir(), "otasign-test-")); dirs.push(d); return d; };
const SCRIPT = resolve(import.meta.dirname, "../scripts/ota-sign.ts");

describe("OTA signing", () => {
  it("creates the key once, outside the repository, readable only by the owner", () => {
    const file = join(tmp(), "cfg", "openhomehub", "ota-signing.key");
    expect(() => loadKey(file, false)).toThrow(/no OTA signing key/);
    const a = loadKey(file, true), b = loadKey(file, true);
    expect([a.created, b.created]).toEqual([true, false]);
    expect(statSync(file).mode & 0o777).toBe(0o600);
    expect(statSync(join(file, "..")).mode & 0o777).toBe(0o700);
    expect(publicKeyRaw(a.key)).toEqual(publicKeyRaw(b.key));
  });

  it("signs the board, version and SHA-256 of the whole image; any change breaks it", () => {
    const { key } = loadKey(join(tmp(), "k"), true), pub = publicKeyRaw(key), img = fwImage("cube");
    expect(otaManifest("cube", "0.9", img)).toMatch(/^openhomehub-ota-v1\nboard=cube\nversion=0\.9\nsize=70000\nsha256=[0-9a-f]{64}\n$/);
    const sig = signImage(key, "cube", "0.9", img);
    expect(sig).toMatch(/^[0-9a-f]{128}$/);
    expect(verifyImage(pub, "cube", "0.9", img, sig)).toBe(true);
    const flipped = img.slice(); flipped[60_000] ^= 1;
    expect(verifyImage(pub, "cube", "0.9", flipped, sig)).toBe(false);                    // one bit anywhere in the image
    expect(verifyImage(pub, "cube", "0.9", img.subarray(0, img.length - 1), sig)).toBe(false);   // cut short
    expect(verifyImage(pub, "orb", "0.9", img, sig)).toBe(false);                         // another board
    expect(verifyImage(pub, "cube", "0.8", img, sig)).toBe(false);                        // another version
    expect(verifyImage(publicKeyRaw(loadKey(join(tmp(), "other"), true).key), "cube", "0.9", img, sig)).toBe(false);   // another key
    expect(verifyImage(pub, "cube", "0.9", img, "")).toBe(false);
    expect(verifyImage(pub, "cube", "0.9", img, "zz".repeat(64))).toBe(false);
    expect(verifyImage(pub, "cube", "0.9", img, sig.slice(0, 10) + (sig[10] === "0" ? "1" : "0") + sig.slice(11))).toBe(false);
  });

  it("signs the form firmware 0.7 and older checks only when asked, and each form verifies only as itself", () => {
    const { key } = loadKey(join(tmp(), "k"), true), pub = publicKeyRaw(key), img = fwImage("orb");
    expect(otaManifest("orb", "0.8", img, "legacy")).toMatch(/^desk-orb-ota-v1\nboard=orb\nversion=0\.8\n/);
    expect(otaManifest("orb", "0.8", img, "legacy").split("\n").slice(1)).toEqual(otaManifest("orb", "0.8", img).split("\n").slice(1));
    const legacy = signImage(key, "orb", "0.8", img, "legacy"), current = signImage(key, "orb", "0.8", img);
    expect(verifyImage(pub, "orb", "0.8", img, legacy, "legacy")).toBe(true);
    expect(verifyImage(pub, "orb", "0.8", img, legacy)).toBe(false);
    expect(verifyImage(pub, "orb", "0.8", img, current, "legacy")).toBe(false);
  });

  it("writes the public key header for the firmware", () => {
    const { key } = loadKey(join(tmp(), "k"), true), h = pubkeyHeader(publicKeyRaw(key));
    expect(h).toMatch(/static const unsigned char OTA_PUBKEY\[32\] = \{\n  (0x[0-9a-f]{2}, ){15}0x[0-9a-f]{2},\n  (0x[0-9a-f]{2}, ){15}0x[0-9a-f]{2}\n\};/);
    expect(h).toMatch(/Do not commit/);
  });

  it("the script makes the header, signs, and never prints the private key", () => {
    const d = tmp(), env = { ...process.env, OPENHOMEHUB_OTA_KEY: join(d, "key", "ota.key"), OPENHOMEHUB_WAKE_KEY: join(d, "key", "wake.key") };
    const bin = join(d, "fw.bin"); writeFileSync(bin, fwImage("orb"));
    const noKey = spawnSync(process.execPath, [SCRIPT, "sign", bin, "orb", "1.0"], { env, encoding: "utf8" });
    expect(noKey.status).toBe(1);                                              // signing never creates a key
    const hdr = spawnSync(process.execPath, [SCRIPT, "header", join(d, "ota_pubkey.h")], { env, encoding: "utf8" });
    expect(hdr.status).toBe(0);
    expect(hdr.stderr).toMatch(/created a new OTA signing key/);
    const sig = execFileSync(process.execPath, [SCRIPT, "sign", bin, "orb", "1.0"], { env, encoding: "utf8" }).trim();
    const pub = execFileSync(process.execPath, [SCRIPT, "pubkey"], { env, encoding: "utf8" }).trim();
    expect(verifyImage(Buffer.from(pub, "hex"), "orb", "1.0", readFileSync(bin), sig)).toBe(true);
    const old = execFileSync(process.execPath, [SCRIPT, "sign", "--legacy", bin, "orb", "1.0"], { env, encoding: "utf8" }).trim();
    expect(verifyImage(Buffer.from(pub, "hex"), "orb", "1.0", readFileSync(bin), old, "legacy")).toBe(true);
    const pem = readFileSync(env.OPENHOMEHUB_OTA_KEY, "utf8"), secret = pem.split("\n").filter(l => l && !l.startsWith("-----")).join("");
    for (const out of [hdr.stdout + hdr.stderr, sig, pub, readFileSync(join(d, "ota_pubkey.h"), "utf8")]) {
      expect(out).not.toContain(secret);
      expect(out).not.toContain("PRIVATE KEY");
    }
    expect(readFileSync(join(d, "ota_pubkey.h"), "utf8")).toContain(pub.slice(0, 2));
    // The header also carries the relay's wake-model key, created on first use like the OTA key.
    expect(hdr.stderr).toMatch(/created the wake-model key/);
    expect(readFileSync(join(d, "ota_pubkey.h"), "utf8")).toMatch(/OTA_PUBKEY\[32\][\s\S]*WAKE_PUBKEY\[32\]/);
    const wpem = readFileSync(env.OPENHOMEHUB_WAKE_KEY, "utf8"), wsecret = wpem.split("\n").filter(l => l && !l.startsWith("-----")).join("");
    expect(readFileSync(join(d, "ota_pubkey.h"), "utf8")).not.toContain(wsecret);
    // The first flash's wake-word store.
    const ww = spawnSync(process.execPath, [SCRIPT, "wake-image", join(d, "ww.bin"), String(0x80000)], { env, encoding: "utf8" });
    expect(ww.status).toBe(0);
    expect(readFileSync(join(d, "ww.bin")).readUInt32LE(0)).toBe(0x57574f44);
  });

  it("the signature travels with the image: stored on upload, sent with the download", async () => {
    const d = tmp(), { key } = loadKey(join(d, "k"), true), img = fwImage("cube"), sig = signImage(key, "cube", "1.1", img);
    const cfg = { ...defaults(d), deviceTokens: ["device-token-0123456789"], otaToken: "ota-token-0123456789abc" };
    srv = createServer(cfg, { attach() {}, offerFirmware() {}, reports: () => [] }, new Firmware(join(d, "fw")), () => {});
    await new Promise<void>(r => srv!.listen(0, "127.0.0.1", r));
    const base = `http://127.0.0.1:${(srv.address() as AddressInfo).port}`;
    const up = await fetch(base + "/fw?board=cube", { method: "POST", body: img, headers: { authorization: "Bearer ota-token-0123456789abc", "x-fw-version": "1.1", "x-fw-sig": sig } });
    expect(up.status).toBe(200);
    const r = await fetch(base + "/fw/bin?board=cube", { headers: { authorization: "Bearer device-token-0123456789" } });
    const got = new Uint8Array(await r.arrayBuffer());
    expect(verifyImage(publicKeyRaw(key), "cube", r.headers.get("x-fw-version")!, got, r.headers.get("x-fw-sig")!)).toBe(true);
  });
});
