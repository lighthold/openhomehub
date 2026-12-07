// The rename from Desk Orb to OpenHomeHub (names.ts): the old environment variables, keychain items, folders and bot tag
// keep an existing install working, and the old folders move to their new place exactly once.
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { afterEach, describe, expect, it } from "vitest";
import { parseTag } from "../src/bots.ts";
import { KEYCHAIN_SERVICE, readKey } from "../src/cloudtts.ts";
import { loadConfig } from "../src/config.ts";
import { configDir, envVar, migrateDir, migrateLegacyDirs, tilde } from "../src/names.ts";
import { OTA_KEY_FILE } from "../src/otasign.ts";
import { WAKE_KEY_FILE } from "../src/wakeword.ts";

let dirs: string[] = [];
afterEach(() => { for (const d of dirs) rmSync(d, { recursive: true, force: true }); dirs = []; });
const tmp = () => { const d = mkdtempSync(join(tmpdir(), "names-test-")); dirs.push(d); return d; };
const put = (file: string, text: string) => { mkdirSync(join(file, ".."), { recursive: true }); writeFileSync(file, text); };
const TOKEN = "device-token-0123456789abcdef";
const support = (home: string, name: string) => join(home, "Library", "Application Support", name);

describe("environment variables", () => {
  it("reads OPENHOMEHUB_*, falls back to the old DESK_ORB_*, and treats empty as unset", () => {
    expect(envVar("DATA", { OPENHOMEHUB_DATA: "/new", DESK_ORB_DATA: "/old" })).toBe("/new");
    expect(envVar("DATA", { DESK_ORB_DATA: "/old" })).toBe("/old");
    expect(envVar("DATA", { OPENHOMEHUB_DATA: "", DESK_ORB_DATA: "/old" })).toBe("/old");
    expect(envVar("DATA", {})).toBeUndefined();
  });

  it("loadConfig takes the data folder and the config file from either name", () => {
    const d = tmp(), oldDir = join(d, "old"), newDir = join(d, "new");
    put(join(oldDir, "config.json"), JSON.stringify({ port: 8801, deviceTokens: [TOKEN] }));
    put(join(newDir, "config.json"), JSON.stringify({ port: 8802, deviceTokens: [TOKEN] }));
    expect(loadConfig({ DESK_ORB_DATA: oldDir }).port).toBe(8801);
    expect(loadConfig({ DESK_ORB_DATA: oldDir, OPENHOMEHUB_DATA: newDir }).dataDir).toBe(newDir);
    expect(loadConfig({ OPENHOMEHUB_DATA: newDir, DESK_ORB_CONFIG: join(oldDir, "config.json") })).toMatchObject({ dataDir: newDir, port: 8801 });
  });

  it("the signing keys follow OPENHOMEHUB_OTA_KEY / OPENHOMEHUB_WAKE_KEY, else the old names", () => {
    const home = tmp();
    expect(OTA_KEY_FILE({ DESK_ORB_OTA_KEY: "/k/ota" }, home)).toBe("/k/ota");
    expect(OTA_KEY_FILE({ DESK_ORB_OTA_KEY: "/k/ota", OPENHOMEHUB_OTA_KEY: "/n/ota" }, home)).toBe("/n/ota");
    expect(WAKE_KEY_FILE({ DESK_ORB_WAKE_KEY: "/k/wake" }, home)).toBe("/k/wake");
    expect(OTA_KEY_FILE({}, home)).toBe(join(home, ".config", "openhomehub", "ota-signing.key"));
  });
});

describe("folders from before the rename", () => {
  it("moves a folder when the new one does not exist, and never over an existing one", () => {
    const d = tmp(), from = join(d, "desk-orb"), to = join(d, "deep", "openhomehub");
    expect(migrateDir(from, to)).toBeNull();                                       // nothing to move
    put(join(from, "config.json"), "old");
    expect(migrateDir(from, to)).toEqual({ from, to });
    expect(readFileSync(join(to, "config.json"), "utf8")).toBe("old");
    expect(existsSync(from)).toBe(false);
    put(join(from, "config.json"), "stale");
    expect(migrateDir(from, to)).toBeNull();                                       // the new one wins; both stay
    expect(readFileSync(join(to, "config.json"), "utf8")).toBe("old");
    expect(readFileSync(join(from, "config.json"), "utf8")).toBe("stale");
  });

  it("the relay's start moves the data and key folders once, keeping their files", () => {
    const home = tmp();
    put(join(support(home, "desk-orb"), "config.json"), "{}");
    put(join(support(home, "desk-orb"), "bots", "bots.json"), "[]");
    put(join(home, ".config", "desk-orb", "ota-signing.key"), "pem");
    const moved = migrateLegacyDirs({}, home);
    expect(moved.map(m => tilde(m.to, home))).toEqual(["~/Library/Application Support/openhomehub", "~/.config/openhomehub"]);
    expect(readFileSync(join(support(home, "openhomehub"), "bots", "bots.json"), "utf8")).toBe("[]");
    expect(readFileSync(join(home, ".config", "openhomehub", "ota-signing.key"), "utf8")).toBe("pem");
    expect(existsSync(support(home, "desk-orb"))).toBe(false);
    expect(migrateLegacyDirs({}, home)).toEqual([]);                               // the second start has nothing to do
  });

  it("leaves the data folder alone when an environment variable names one", () => {
    const home = tmp();
    put(join(support(home, "desk-orb"), "config.json"), "{}");
    expect(migrateLegacyDirs({ DESK_ORB_DATA: support(home, "desk-orb") }, home)).toEqual([]);
    expect(migrateLegacyDirs({ OPENHOMEHUB_DATA: join(home, "elsewhere") }, home)).toEqual([]);
    expect(existsSync(join(support(home, "desk-orb"), "config.json"))).toBe(true);
  });

  it("the key folder also moves when a script asks for a key first, and says so without the user name", () => {
    const home = tmp(), notes: string[] = [];
    put(join(home, ".config", "desk-orb", "wake-signing.key"), "pem");
    expect(configDir(home, m => notes.push(`${tilde(m.from, home)} -> ${tilde(m.to, home)}`))).toBe(join(home, ".config", "openhomehub"));
    expect(notes).toEqual(["~/.config/desk-orb -> ~/.config/openhomehub"]);
    expect(WAKE_KEY_FILE({}, home)).toBe(join(home, ".config", "openhomehub", "wake-signing.key"));
    expect(readFileSync(WAKE_KEY_FILE({}, home), "utf8")).toBe("pem");
  });
});

describe("keychain items and the bot tag", () => {
  it("reads a cloud voice key from the new keychain item, else the old one", () => {
    const calls: string[] = [];
    const run = ((_cmd: string, args: string[]) => {
      calls.push(args[2]);
      return { status: args[2] === "desk-orb-elevenlabs" ? 0 : 44, stdout: "old-kc-key-123456" };
    }) as never;
    expect(KEYCHAIN_SERVICE.elevenlabs).toBe("openhomehub-elevenlabs");
    expect(readKey("elevenlabs", {}, run)).toEqual({ key: "old-kc-key-123456", from: "keychain" });
    expect(calls).toEqual(["openhomehub-elevenlabs", "desk-orb-elevenlabs"]);
  });

  it("takes #openhomehub and, for agents tagged before the rename, #deskorb", () => {
    expect(parseTag("Kitchen helper #openhomehub:Hey_Kira:en")).toEqual({ wake: "Hey Kira", lang: "en" });
    expect(parseTag("Kitchen helper #deskorb:Kira")).toEqual({ wake: "Kira" });
    expect(parseTag("#OpenHomeHub")).toEqual({});
    expect(parseTag("#openhomehubish")).toBeNull();
  });
});
