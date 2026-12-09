// Configuration (config.ts), the example config and the OpenCode agent settings.
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { afterEach, describe, expect, it } from "vitest";
import { defaults, devicesOf, loadConfig, merge, resolveAgent, validate } from "../src/config.ts";
import { OPENCODE_ENV } from "../src/presets.ts";

const EXAMPLE = resolve(import.meta.dirname, "../config.example.json");
const TOKEN = "device-token-0123456789abcdef";
let dir = "";
afterEach(() => { if (dir) rmSync(dir, { recursive: true, force: true }); dir = ""; });
function load(json: object | string) {
  dir = mkdtempSync(join(tmpdir(), "config-test-"));
  writeFileSync(join(dir, "config.json"), typeof json === "string" ? json : JSON.stringify(json));
  return loadConfig({ OPENHOMEHUB_DATA: dir });
}

describe("voice config", () => {
  it("Qwen is the default voice; the macOS engines of older versions still load", () => {
    expect(load({ deviceTokens: [TOKEN] }).tts).toMatchObject({ engine: "qwen", firstChunkMs: 1500, qwen: { model: "0.6B", speaker: { de: "eric", en: "eric" }, pool: 0 } });
    expect(load({ deviceTokens: [TOKEN], tts: { engine: "auto" } }).tts.engine).toBe("qwen");
    expect(load({ deviceTokens: [TOKEN], tts: { engine: "speechd" } }).tts).toMatchObject({ engine: "macos" });
    expect(load({ deviceTokens: [TOKEN], tts: { engine: "say" } }).tts).toMatchObject({ engine: "macos", sayOnly: true });
    expect(load({ deviceTokens: [TOKEN], tts: { qwen: { speaker: { de: "Ryan" } } } }).tts.qwen.speaker).toEqual({ de: "ryan", en: "eric" });
  });
  it("a voice clone needs the speaker's consent in the config", () => {
    const clone = { audio: "/Users/you/voice.wav", text: "Hallo, das ist meine Stimme." };
    expect(() => load({ deviceTokens: [TOKEN], tts: { qwen: { clone } } })).toThrow(/consent to true .* permission/);
    expect(load({ deviceTokens: [TOKEN], tts: { qwen: { clone: { ...clone, consent: true } } } }).tts.qwen.clone.consent).toBe(true);
  });
});

describe("config", () => {
  it("the example lists every key the relay has", () => {
    const keys = (o: object, p = ""): string[] => Object.entries(o).flatMap(([k, v]) =>
      v && typeof v === "object" && !Array.isArray(v) && Object.keys(v).length ? keys(v, p + k + ".") : [p + k]);
    const ex = JSON.parse(readFileSync(EXAMPLE, "utf8"));
    const want = keys(defaults("/x")).filter(k => k !== "dataDir" && k !== "file").sort();
    expect(keys(ex).sort()).toEqual(want);
  });
  it("the example works as it is (devices pair later), and a placeholder token is refused", () => {
    const ex = JSON.parse(readFileSync(EXAMPLE, "utf8"));
    expect(devicesOf(load(ex))).toEqual([]);
    expect(load(ex).homeAssistant).toEqual({ url: "", token: "" });
    expect(() => load({ ...ex, devices: [{ token: "REPLACE_ME_with_a_token", name: "Küche", room: "kitchen" }] })).toThrow(/REPLACE_ME placeholder/);
    const c = load({ ...ex, devices: [{ token: TOKEN, name: "Küche", room: "kitchen" }] });
    expect(devicesOf(c)).toEqual([{ token: TOKEN, name: "Küche", room: "kitchen", id: "kueche", conversationGroup: "", sessionId: "", bots: null }]);
    expect(c.otaToken).toBe("");                                        // placeholder: uploads off
    expect(c.timezone).toBe(Intl.DateTimeFormat().resolvedOptions().timeZone);
    expect(c.agent.cwd).toBe(join(dir, "workspace"));
    expect(c.agent.command).toEqual(["opencode", "acp"]);
    expect(c.home).toEqual({ lat: null, lon: null, place: "" });
  });
  it("merges a partial config over the defaults", () => {
    const c = load({ deviceTokens: [TOKEN], vad: { endSilenceMs: 500 }, agent: { options: { model: "x" } } });
    expect(c.vad).toMatchObject({ endSilenceMs: 500, maxTurnSeconds: 15 });
    expect(c.agent.command).toEqual(["opencode", "acp"]);
    expect(c.agent.options).toEqual({ model: "x" });
    expect(c.port).toBe(8787);
    expect(c.dataDir).toBe(dir);
  });
  it("says what is wrong", () => {
    expect(() => load("{ nope")).toThrow(/cannot read .*config.json.*config.example.json/);
    expect(devicesOf(load({}))).toEqual([]);                            // no devices yet: they pair (pairing.ts)
    expect(() => load({ homeAssistant: { url: "http://192.0.2.10:8123", token: "" } })).toThrow(/both url and token/);
    expect(() => load({ homeAssistant: { url: "ftp://x", token: "t".repeat(40) } })).toThrow(/homeAssistant.url/);
    expect(() => load({ devices: [{ token: TOKEN, name: "A", room: "", hw: "nope" }] })).toThrow(/hw must be/);
    expect(() => load({ deviceTokens: ["short"] })).toThrow(/at least 16/);
    expect(() => load({ deviceTokens: [TOKEN], otaToken: "short" })).toThrow(/otaToken/);
    expect(() => load({ deviceTokens: [TOKEN], timezone: "Mars/Olympus" })).toThrow(/IANA/);
    expect(() => load({ deviceTokens: [TOKEN], home: { lat: 52.5 } })).toThrow(/both be numbers/);
    expect(() => load({ deviceTokens: [TOKEN], agent: { session: "forever" } })).toThrow(/agent.session/);
    expect(() => load({ deviceTokens: [TOKEN], port: 70000 })).toThrow(/port/);
    expect(() => load({ deviceTokens: [TOKEN], look: { eyeColor: "blue" } })).toThrow(/look.eyeColor/);
    expect(() => load({ deviceTokens: [TOKEN], tts: { engine: "polly" } })).toThrow(/tts.engine/);
    expect(() => load({ deviceTokens: [TOKEN], tts: { rate: 900 } })).toThrow(/tts.rate/);
    expect(() => load({ deviceTokens: [TOKEN], tts: { qwen: { model: "7B" } } })).toThrow(/tts.qwen.model/);
    expect(() => load({ deviceTokens: [TOKEN], tts: { qwen: { speaker: { de: "Helga" } } } })).toThrow(/tts.qwen.speaker.de must be one of/);
    expect(() => load({ deviceTokens: [TOKEN], tts: { firstChunkMs: 50 } })).toThrow(/tts.firstChunkMs/);
    expect(() => load({ deviceTokens: [TOKEN], tts: { elevenlabs: { baseUrl: "http://example.com" } } })).toThrow(/tts.elevenlabs.baseUrl/);
    expect(() => load({ deviceTokens: [TOKEN], approvals: { timeoutSeconds: 1 } })).toThrow(/approvals.timeoutSeconds/);
    expect(() => load({ deviceTokens: [TOKEN], meeting: { maxMinutes: 0 } })).toThrow(/meeting.maxMinutes/);
  });
  it("puts notes and meetings in the data directory unless set", () => {
    const c = load({ deviceTokens: [TOKEN], notes: { dir: "" }, meeting: { dir: "" } });
    expect(c.notes.dir).toBe(join(dir, "notes"));
    expect(c.meeting.dir).toBe(join(dir, "meetings"));
    expect(c.approvals).toEqual({ enabled: true, timeoutSeconds: 60, voice: true, touchOnly: ["execute", "edit", "delete", "move", "other", "fetch", "switch_mode"] });
  });
  it("runs OpenCode: another opencode binary may be set, other agents are refused", () => {
    expect(load({ deviceTokens: [TOKEN], agent: { command: ["/opt/oc/bin/opencode", "acp"] } }).agent.command).toEqual(["/opt/oc/bin/opencode", "acp"]);
    // Configs of versions with agent presets: what still means OpenCode over HTTP loads, the keys are dropped.
    const old = load({ deviceTokens: [TOKEN], agent: { preset: "opencode", mcp: "auto" } }).agent as unknown as Record<string, unknown>;
    expect(old.preset).toBeUndefined();
    expect(old.mcp).toBeUndefined();
    expect(() => load({ deviceTokens: [TOKEN], agent: { preset: "codex" } })).toThrow(/agent.preset "codex": the relay runs only OpenCode/);
    expect(() => load({ deviceTokens: [TOKEN], agent: { preset: "custom", command: ["my-agent", "--acp"] } })).toThrow(/only OpenCode/);
    expect(() => load({ deviceTokens: [TOKEN], agent: { mcp: "stdio" } })).toThrow(/agent.mcp: the device tools reach OpenCode over HTTP/);
  });
  it("the relay's OpenCode settings sit under the config's own", () => {
    const a = resolveAgent({ ...defaults("/x").agent, env: { EXTRA: "1" } });
    expect(Object.keys(a.env).sort()).toEqual(["EXTRA", "OPENCODE_CONFIG_CONTENT", "OPENCODE_DISABLE_CLAUDE_CODE"]);
    expect(resolveAgent({ ...defaults("/x").agent, env: { OPENCODE_DISABLE_CLAUDE_CODE: "0" } }).env.OPENCODE_DISABLE_CLAUDE_CODE).toBe("0");
  });
  it("merge replaces arrays and scalars, and merges objects", () => {
    expect(merge({ a: [1, 2], b: { c: 1, d: 2 } }, { a: [3], b: { d: 5 } })).toEqual({ a: [3], b: { c: 1, d: 5 } });
    expect(merge({ a: 1 }, undefined)).toEqual({ a: 1 });
  });
  it("the OpenCode agent orb can only use the device tools and the web", () => {
    const conf = JSON.parse(OPENCODE_ENV.OPENCODE_CONFIG_CONTENT);
    expect(conf.default_agent).toBe("orb");
    expect(conf.agents.orb.permissions[0]).toEqual({ action: "*", resource: "*", effect: "deny" });
    const allowed = conf.agents.orb.permissions.filter((p: { effect: string }) => p.effect === "allow").map((p: { action: string }) => p.action);
    expect(allowed).toEqual(["openhomehub_*", "webfetch", "websearch"]);
  });
  it("devices: names, rooms and ids; deviceTokens still work, each a device named after its place", () => {
    const c = load({ devices: [{ token: TOKEN, name: "Küche", room: "kitchen" }, { token: TOKEN + "2", name: "Kinderzimmer", room: "kids room", conversationGroup: "" },
                               { token: TOKEN + "3", name: "Wohnzimmer Süd", id: "living" }],
                     deviceTokens: [TOKEN, TOKEN + "4"] });                                     // a listed token is not added twice
    expect(devicesOf(c).map(d => [d.id, d.name, d.room])).toEqual([["kueche", "Küche", "kitchen"], ["kinderzimmer", "Kinderzimmer", "kids room"],
                                                                   ["living", "Wohnzimmer Süd", ""], ["device-4", "Device 4", ""]]);
    expect(devicesOf(load({ deviceTokens: [TOKEN, TOKEN + "2"] })).map(d => [d.id, d.name])).toEqual([["device-1", "Device 1"], ["device-2", "Device 2"]]);
    expect(() => load({ devices: [{ token: TOKEN, name: "A" }, { token: TOKEN, name: "B" }] })).toThrow(/same token/);
    expect(() => load({ devices: [{ token: TOKEN, name: "Küche" }, { token: TOKEN + "2", name: "küche" }] })).toThrow(/id "kueche"/);
    expect(() => load({ devices: [{ token: TOKEN, name: "A", id: "Not Valid" }] })).toThrow(/device id/);
    expect(() => load({ devices: [{ token: "REPLACE_ME" + "x".repeat(12), name: "A" }] })).toThrow(/REPLACE_ME/);
    expect(() => load({ devices: [{ token: "short", name: "A" }] })).toThrow(/at least 16/);
    expect(() => load({ deviceTokens: [TOKEN], stt: { pool: 9 } })).toThrow(/stt.pool/);
    expect(() => load({ deviceTokens: [TOKEN], duplicateWake: { windowMs: -1 } })).toThrow(/duplicateWake/);
    expect(() => load({ deviceTokens: [TOKEN], agent: { idleStopMinutes: -5 } })).toThrow(/idleStopMinutes/);
  });
  it("validate leaves a good config alone", () => {
    const c = { ...defaults("/x"), deviceTokens: [TOKEN] };
    expect(validate(c)).toBe(c);
  });
});
