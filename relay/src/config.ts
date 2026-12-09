// The relay's configuration: config.json in the data directory, merged over the defaults below. The real file holds
// device tokens and the home location and is never committed; config.example.json in the repository shows every key.
import { readFileSync } from "node:fs";
import { join, resolve } from "node:path";
import type * as acp from "@agentclientprotocol/sdk";
import { defaultDataDir, envVar } from "./names.ts";
import { slug } from "./notes.ts";
import { OPENCODE_COMMAND, OPENCODE_ENV } from "./presets.ts";
import { QWEN_SPEAKERS, type QwenSize } from "./qwenmodels.ts";
import { DEVICE_SERVER, type McpScope } from "./scope.ts";
import { ENGINES, type Engine } from "./tts.ts";
import type { VadConfig } from "./vad.ts";

export type SessionMode = "conversation" | "persistent";

export type AgentConfig = {
  command: string[];               // OpenCode's ACP server: ["opencode", "acp"] ([] = that), or another opencode binary
  env: Record<string, string>;     // extra environment for it, over the relay's own (presets.ts OPENCODE_ENV)
  cwd: string;                     // the session's working directory (an empty folder in the data directory)
  session: SessionMode;            // a fresh session per conversation, or one long-lived session
  sessionId: string;               // persistent: the agent session to attach to ("" = create one once and keep it)
  closeSessions: "keep" | "close" | "delete";   // what happens to a conversation's session when it ends
  // "device-only": the agent gets the device tools and extraMcpServers, none of the MCP servers of its own
  // configuration (scope.ts); "inherit": its own as well.
  mcpScope: McpScope;
  extraMcpServers: acp.McpServer[]; // more MCP servers for every session, as in ACP session/new (e.g. Home Assistant)
  options: Record<string, string>; // ACP session config options to set, e.g. {"model": "openai/gpt-5.5"}
  allow: string[];                 // permission requests to approve: tool title patterns ("*" wildcard) or "kind:<kind>"
  turnTimeoutSeconds: number;      // give up on an answer after this long
  persona: boolean;                // send the voice persona with the first message of each session
  idleStopMinutes: number;         // stop a device's agent process after this long without a turn (0 = keep it running)
  bot?: string;                    // set by the relay for a bot's brain: the OpenCode agent its sessions run (bots.ts)
};

// One device of the household, identified by its token. id names its state folder (devices/<id>/) and the logs; it is
// the name in lower case (ä -> ae) unless set. conversationGroup: devices with the same group share one agent
// conversation (opt-in, for an open-plan space); sessionId: this device's long-lived agent session (persistent mode).
// bots: the OpenCode agents (bots.ts) this device may wake besides the default bot (absent: every bot).
// hw: the chip id a paired device reported (pairing.ts), so pairing it again replaces its token instead of adding it twice.
export type DeviceConfig = { token: string; name: string; room: string; id?: string; conversationGroup?: string; sessionId?: string; bots?: string[]; hw?: string };
export type Device = { token: string; name: string; room: string; id: string; conversationGroup: string; sessionId: string; bots: string[] | null };

// On-device approvals of the agent's permission requests (brain.ts permissionOutcome, device.ts approve).
export type ApprovalConfig = {
  enabled: boolean;                // false: refuse everything the policy does not allow, as before
  timeoutSeconds: number;          // no answer within this: refused
  voice: boolean;                  // a spoken yes or no counts
  // Tool kinds only a tap on Allow approves (never a spoken yes); refused on boards without buttons. By default also
  // "other" (third-party MCP tools), "fetch" (web requests, which can carry data out) and "switch_mode".
  touchOnly: string[];
};

// The voice (tts.ts). engine: the default for every device (a device can switch by voice); firstChunkMs: how long an
// engine may take to the first audio of a sentence before the next engine in the chain speaks it.
export type TtsConfig = {
  engine: Engine;
  firstChunkMs: number;
  voices: { de: string; en: string }; rate: number; pool: number;     // the macOS voices and their helpers
  // Qwen3-TTS: the model size, the preset speaker per language, the helpers (0 = one per device, at most 2), the size
  // of the streamed pieces, and an optional voice clone from a reference recording (consent required).
  qwen: { model: QwenSize; speaker: { de: string; en: string }; pool: number; chunkMs: number; clone: { audio: string; text: string; consent: boolean } };
  elevenlabs: { voiceId: string; modelId: string; baseUrl: string };
  fishaudio: { referenceId: string; model: string; latency: "low" | "normal" | "balanced"; baseUrl: string };
  sayOnly?: boolean;               // tts.engine "say" of older versions: macOS voices through `say` only
};

export type Config = {
  dataDir: string;
  file: string;                    // config.json itself: pairing writes new devices into it (configfile.ts)
  host: string; port: number;
  // Announce the relay on the LAN as _openhomehub._tcp (advertise.ts), so devices without an address find it.
  advertise: boolean;
  // Home Assistant for the devices' smart-home control, asked by the relay (homeassistant.ts); the token never leaves
  // this Mac. Empty: each device asks with what it was built or set up with (firmware home.cpp), if anything.
  homeAssistant: { url: string; token: string };
  devices: DeviceConfig[];
  deviceTokens: string[];          // the older form: tokens only, each a device named "Device <n>"
  otaToken: string;
  timezone: string;
  home: { lat: number | null; lon: number | null; place: string };
  assistantName: string; ownerName: string;
  defaultLanguage: "de" | "en";
  conversationIdleSeconds: number;
  agent: AgentConfig;
  // pool: speech helpers kept running, so devices do not wait for each other (0 = one per device, at most 4)
  stt: { command: string[]; model: string; language: string; timeoutSeconds: number; pool: number };
  tts: TtsConfig;
  // Two devices that hear the same person: turns that start within windowMs of each other with nearly the same
  // transcript are one question; the device that heard it louder answers (0 turns this off).
  duplicateWake: { windowMs: number };
  // The second opinion on a wake word (verify.ts): with the device's pre-roll, speech to text checks that the bot's name
  // was said, and a refusal sends the device back to idle. Every error and a check slower than timeoutMs accept.
  wakeVerify: { enabled: boolean; timeoutMs: number };
  look: { eyeColor: string; accentColor: string };   // the device's eye and accent colours, "#RRGGBB"
  approvals: ApprovalConfig;
  notes: { dir: string };                            // quick notes, one markdown file each ("" = <data dir>/notes)
  meeting: { dir: string; maxMinutes: number; chunkSeconds: number; summaryTimeoutSeconds: number };
  notifications: { keep: number; speakHigh: boolean };
  vad: VadConfig;                                    // end of speech (vad.ts, smartturn.ts)
  mcpPort: number;
  // Bots with wake words of their own (bots.ts, discovery.ts, wakeword.ts). enabled: false keeps only the default bot.
  // trainCommand: the training script ([] = tools/wakeword/train.sh); quickTraining: its short run (for trying it out).
  // personalSamples: devices may send recordings of real wakes and near misses (the firmware does not send them yet),
  // kept in <data>/wakeword/personal and added to the bot's next training (wakeclips.ts; off deletes them at start);
  // personalRetrainAfter: that many new recordings of a bot start a retraining (0: only a new wake word trains).
  bots: { enabled: boolean; trainCommand: string[]; quickTraining: boolean; personalSamples: boolean; personalRetrainAfter: number };
  // Extra screens (screens.ts). apiKey: bearer key of the HTTP API for the owner's scripts (screenapi.ts; "" = off).
  screens: { apiKey: string };
  // The agent monitor (agentmonitor.ts): a screen with the owner's OpenCode sessions. Off by default (it shows session
  // titles, on every device unless devices names some). devices: names, rooms or ids ([] = all); keepDoneMinutes: how long
  // a finished session stays listed; serviceFile: OpenCode's registration file ("" = its default place).
  agentMonitor: { enabled: boolean; devices: string[]; keepDoneMinutes: number; serviceFile: string };
  // Release updates (updates.ts): check: look at repo's latest GitHub release every 6 hours; auto: install a verified
  // release without asking (off: the devices show a card and `npm run update -- --install` installs it).
  updates: { check: boolean; auto: boolean; repo: string };
};

// The default Qwen speaker: among the clearest to Hex in German and English on the test Mac (README, Voice), the same
// voice in both languages.
export const QWEN_DEFAULT_SPEAKER = { de: "eric", en: "eric" };
export const DEFAULT_DATA_DIR = defaultDataDir();
const SYSTEM_TZ = () => Intl.DateTimeFormat().resolvedOptions().timeZone || "UTC";

export function defaults(dataDir: string): Config {
  return {
    dataDir, file: join(dataDir, "config.json"),
    host: "0.0.0.0", port: 8787, advertise: true,
    homeAssistant: { url: "", token: "" },
    devices: [], deviceTokens: [], otaToken: "",
    timezone: SYSTEM_TZ(),                                                 // the Mac's own time zone unless set
    home: { lat: null, lon: null, place: "" },
    assistantName: "Orb", ownerName: "",
    defaultLanguage: "de",
    conversationIdleSeconds: 300,
    agent: {
      command: [], env: {}, cwd: join(dataDir, "workspace"),
      session: "conversation", sessionId: "", closeSessions: "close", mcpScope: "device-only", extraMcpServers: [], options: {},
      allow: [], turnTimeoutSeconds: 90, persona: true, idleStopMinutes: 30,
    },
    stt: { command: ["/Applications/Hex.app/Contents/MacOS/hex", "service", "--embedded"], model: "cohere_transcribe_2", language: "auto", timeoutSeconds: 20, pool: 0 },
    tts: {
      engine: "qwen", firstChunkMs: 1500, voices: { de: "Anna", en: "Samantha" }, rate: 0, pool: 0,
      qwen: { model: "0.6B", speaker: { de: QWEN_DEFAULT_SPEAKER.de, en: QWEN_DEFAULT_SPEAKER.en }, pool: 0, chunkMs: 320, clone: { audio: "", text: "", consent: false } },
      elevenlabs: { voiceId: "JBFqnCBsd6RMkjVDRZzb", modelId: "eleven_flash_v2_5", baseUrl: "https://api.elevenlabs.io" },
      fishaudio: { referenceId: "", model: "s3-pro", latency: "balanced", baseUrl: "https://api.fish.audio" },
    },
    duplicateWake: { windowMs: 1500 },
    wakeVerify: { enabled: true, timeoutMs: 1000 },
    look: { eyeColor: "#FFC56B", accentColor: "#FFC56B" },
    approvals: { enabled: true, timeoutSeconds: 60, voice: true, touchOnly: ["execute", "edit", "delete", "move", "other", "fetch", "switch_mode"] },
    notes: { dir: join(dataDir, "notes") },
    meeting: { dir: join(dataDir, "meetings"), maxMinutes: 180, chunkSeconds: 30, summaryTimeoutSeconds: 300 },
    notifications: { keep: 20, speakHigh: true },
    vad: { engine: "auto", endSilenceMs: 700, maxTurnSeconds: 15, noSpeechSeconds: 8, minSpeechMs: 200, thresholdDb: -45, marginDb: 12,
           speechThreshold: 0.5, silenceThreshold: 0.35, pauseMs: 200, maxPauseMs: 2000, turnThreshold: 0.5 },
    mcpPort: 8788,
    bots: { enabled: true, trainCommand: [], quickTraining: false, personalSamples: false, personalRetrainAfter: 30 },
    screens: { apiKey: "" },
    agentMonitor: { enabled: false, devices: [], keepDoneMinutes: 30, serviceFile: "" },
    updates: { check: true, auto: false, repo: "lighthold/openhomehub" },
  };
}

type Json = Record<string, unknown>;
const isObj = (v: unknown): v is Json => typeof v === "object" && v !== null && !Array.isArray(v);
// Deep merge of plain objects; arrays and scalars from `over` replace those in `base`.
export function merge<T>(base: T, over: unknown): T {
  if (!isObj(base) || !isObj(over)) return (over === undefined ? base : over) as T;
  const out: Json = { ...base };
  for (const [k, v] of Object.entries(over)) out[k] = k in out ? merge(out[k], v) : v;
  return out as T;
}

// Fills in OpenCode's command and the relay's environment for it under anything the config sets itself.
export function resolveAgent(a: AgentConfig): AgentConfig {
  return { ...a, command: a.command.length ? a.command : OPENCODE_COMMAND, env: { ...OPENCODE_ENV, ...a.env } };
}

const placeholder = (t: string) => /REPLACE_ME/i.test(t);

// Every device: the devices list, then each token of deviceTokens that the list does not have yet ("Device 1" ...).
export function devicesOf(c: Pick<Config, "devices" | "deviceTokens">): Device[] {
  const out: Device[] = (Array.isArray(c.devices) ? c.devices : []).map((d, i) => {
    const name = typeof d?.name === "string" && d.name.trim() ? d.name.trim() : `Device ${i + 1}`;
    return { token: String(d?.token ?? ""), name, room: typeof d?.room === "string" ? d.room.trim() : "",
             id: typeof d?.id === "string" && d.id ? d.id : slug(name) || `device-${i + 1}`,
             conversationGroup: typeof d?.conversationGroup === "string" ? d.conversationGroup.trim() : "",
             sessionId: typeof d?.sessionId === "string" ? d.sessionId : "",
             bots: Array.isArray(d?.bots) ? d.bots.filter((b): b is string => typeof b === "string") : null };
  });
  for (const t of c.deviceTokens ?? []) {
    if (out.some(d => d.token === t)) continue;
    let n = out.length + 1;
    while (out.some(d => d.id === `device-${n}`)) n++;
    out.push({ token: t, name: `Device ${n}`, room: "", id: `device-${n}`, conversationGroup: "", sessionId: "", bots: null });
  }
  return out;
}

// Empty strings in config.json mean "the default" (the example config lists every key, some of them empty).
export function normalize(c: Config): Config {
  if (!c.timezone) c.timezone = SYSTEM_TZ();
  if (!c.agent.cwd) c.agent.cwd = join(c.dataDir, "workspace");

  if (!c.notes.dir) c.notes.dir = join(c.dataDir, "notes");
  if (!c.meeting.dir) c.meeting.dir = join(c.dataDir, "meetings");
  if (!c.otaToken || placeholder(c.otaToken)) c.otaToken = "";        // no OTA token: firmware uploads are off
  if (typeof c.screens?.apiKey === "string" && placeholder(c.screens.apiKey)) c.screens.apiKey = "";   // no key: the screen API is off
  // tts.engine of older versions: "auto" (the best voice there is) is Qwen now; "speechd" and "say" were macOS renderers.
  const engine = c.tts.engine as string;
  if (engine === "auto" || !engine) c.tts.engine = "qwen";
  else if (engine === "speechd") c.tts.engine = "macos";
  else if (engine === "say") { c.tts.engine = "macos"; c.tts.sayOnly = true; }
  if (typeof c.tts.qwen.speaker?.de === "string") c.tts.qwen.speaker = { de: c.tts.qwen.speaker.de.toLowerCase() || QWEN_DEFAULT_SPEAKER.de, en: (c.tts.qwen.speaker.en ?? "").toLowerCase() || QWEN_DEFAULT_SPEAKER.en };
  return c;
}

// agent.extraMcpServers: ACP McpServer entries, each with its own name (not the device tools' "openhomehub").
function extraServerErrors(list: unknown): string[] {
  if (!Array.isArray(list)) return ["agent.extraMcpServers must be a list"];
  const errs: string[] = [], seen = new Set<string>();
  const pairs = (v: unknown) => Array.isArray(v) && v.every(p => isObj(p) && typeof p.name === "string" && typeof p.value === "string");
  list.forEach((s, i) => {
    const at = `agent.extraMcpServers[${i}]`;
    if (!isObj(s) || typeof s.name !== "string" || !/^[A-Za-z0-9_-]{1,64}$/.test(s.name)) { errs.push(`${at} needs a name of letters, digits, "_" and "-"`); return; }
    if (s.name === DEVICE_SERVER || seen.has(s.name)) errs.push(`${at}: the name "${s.name}" is taken`);
    seen.add(s.name);
    if (s.type === "http" || s.type === "sse") {
      if (typeof s.url !== "string" || !/^https?:\/\//.test(s.url)) errs.push(`${at}: url must be an http(s) URL`);
      if (!pairs(s.headers ?? [])) errs.push(`${at}: headers must be a list of {"name", "value"}`);
      if (s.headers === undefined) s.headers = [];
    } else if (s.type === undefined) {
      if (typeof s.command !== "string" || !s.command) errs.push(`${at}: needs a command (stdio) or "type": "http" with a url`);
      if (s.args === undefined) s.args = [];
      if (s.env === undefined) s.env = [];
      if (!Array.isArray(s.args) || !s.args.every(a => typeof a === "string")) errs.push(`${at}: args must be a list of strings`);
      if (!pairs(s.env)) errs.push(`${at}: env must be a list of {"name", "value"}`);
    } else errs.push(`${at}: type must be "http" or "sse", or left out for a stdio server`);
  });
  return errs;
}

export function validate(c: Config): Config {
  const errs: string[] = [];
  if (!Array.isArray(c.devices) || !Array.isArray(c.deviceTokens)) errs.push("devices and deviceTokens must be lists");
  const devs = devicesOf({ devices: Array.isArray(c.devices) ? c.devices : [], deviceTokens: Array.isArray(c.deviceTokens) ? c.deviceTokens : [] });
  const tokens = devs.map(d => d.token);
  if (tokens.some(t => typeof t !== "string" || t.length < 16)) errs.push("every device token must be a string of at least 16 characters");
  if (tokens.some(t => placeholder(t))) errs.push("a device token still holds the REPLACE_ME placeholder: put the token from firmware secrets.h there");
  if (new Set(tokens).size !== tokens.length) errs.push("two devices have the same token: give each device its own");
  if (devs.some(d => !/^[a-z0-9][a-z0-9-]{0,31}$/.test(d.id))) errs.push('a device id must be 1 to 32 characters a-z, 0-9 and "-" (set "id" for a name without letters or digits)');
  const ids = devs.map(d => d.id), dup = ids.find((x, i) => ids.indexOf(x) !== i);
  if (dup) errs.push(`two devices have the id "${dup}": give one of them another name or an "id"`);
  (Array.isArray(c.devices) ? c.devices : []).forEach((d, i) => {
    if (d?.bots !== undefined && (!Array.isArray(d.bots) || !d.bots.every(b => typeof b === "string" && /^[A-Za-z0-9_.-]{1,64}$/.test(b))))
      errs.push(`devices[${i}].bots must be a list of OpenCode agent names (the file names in ~/.config/opencode/agents without .md)`);
  });
  if (typeof c.bots?.enabled !== "boolean" || !Array.isArray(c.bots.trainCommand) || typeof c.bots.quickTraining !== "boolean")
    errs.push('bots must be {"enabled": true|false, "trainCommand": [], "quickTraining": false}');
  if (typeof c.bots?.personalSamples !== "boolean") errs.push("bots.personalSamples must be true or false");
  if (!(Number.isInteger(c.bots?.personalRetrainAfter) && c.bots.personalRetrainAfter >= 0 && c.bots.personalRetrainAfter <= 1000))
    errs.push("bots.personalRetrainAfter must be 0 (off) to 1000 recordings");
  (Array.isArray(c.devices) ? c.devices : []).forEach((d, i) => {
    if (d?.hw !== undefined && (typeof d.hw !== "string" || !/^[0-9A-F]{4,16}$/.test(d.hw))) errs.push(`devices[${i}].hw must be the chip id the device reported when it was paired`);
  });
  if (typeof c.advertise !== "boolean") errs.push("advertise must be true or false");
  const ha = c.homeAssistant;
  if (typeof ha?.url !== "string" || typeof ha.token !== "string") errs.push('homeAssistant must be {"url": "", "token": ""}');
  else {
    if (ha.url && !/^https?:\/\/[^\s"\\]+$/.test(ha.url)) errs.push("homeAssistant.url must be an http:// or https:// address, e.g. http://192.0.2.10:8123");
    if (!ha.url !== !ha.token) errs.push("homeAssistant needs both url and token (or neither)");
    if (ha.token && (ha.token.length > 400 || /[\s"\\]/.test(ha.token) || placeholder(ha.token))) errs.push("homeAssistant.token must be a Home Assistant long-lived access token");
  }
  if (c.otaToken && c.otaToken.length < 16) errs.push("otaToken must be at least 16 characters (or empty to turn uploads off)");
  if (typeof c.screens?.apiKey !== "string" || (c.screens.apiKey && c.screens.apiKey.length < 16))
    errs.push("screens.apiKey must be at least 16 characters (or empty to turn the screen API off)");
  const am = c.agentMonitor;
  if (typeof am?.enabled !== "boolean" || !Array.isArray(am.devices) || !am.devices.every(x => typeof x === "string") || typeof am.serviceFile !== "string")
    errs.push('agentMonitor must be {"enabled": true|false, "devices": [names or rooms], "keepDoneMinutes": 30, "serviceFile": ""}');
  else if (!(Number.isFinite(am.keepDoneMinutes) && am.keepDoneMinutes >= 0 && am.keepDoneMinutes <= 1440)) errs.push("agentMonitor.keepDoneMinutes must be 0 to 1440");
  const up = c.updates;
  if (typeof up?.check !== "boolean" || typeof up.auto !== "boolean" || typeof up.repo !== "string" || !/^[A-Za-z0-9_.-]+\/[A-Za-z0-9_.-]+$/.test(up.repo))
    errs.push('updates must be {"check": true|false, "auto": true|false, "repo": "owner/name"}');
  try { new Intl.DateTimeFormat("en", { timeZone: c.timezone }); } catch { errs.push(`timezone "${c.timezone}" is not an IANA time zone such as Europe/Berlin`); }
  const { lat, lon } = c.home;
  if ((lat === null) !== (lon === null) || (lat !== null && (typeof lat !== "number" || lat < -90 || lat > 90)) || (lon !== null && (typeof lon !== "number" || lon < -180 || lon > 180)))
    errs.push("home.lat and home.lon must both be numbers (degrees) or both null");
  if (!["de", "en"].includes(c.defaultLanguage)) errs.push('defaultLanguage must be "de" or "en"');
  if (!["conversation", "persistent"].includes(c.agent.session)) errs.push('agent.session must be "conversation" or "persistent"');
  // Keys of versions that ran other ACP agents: what still means OpenCode over HTTP passes, anything else is refused.
  const old = c.agent as unknown as Record<string, unknown>;
  if (old.preset !== undefined && old.preset !== "opencode") errs.push(`agent.preset "${String(old.preset)}": the relay runs only OpenCode now; remove agent.preset (and agent.command if it starts another agent)`);
  if (old.mcp !== undefined && old.mcp !== "auto" && old.mcp !== "http") errs.push("agent.mcp: the device tools reach OpenCode over HTTP; remove agent.mcp");
  delete old.preset; delete old.mcp;
  if (!["device-only", "inherit"].includes(c.agent.mcpScope)) errs.push('agent.mcpScope must be "device-only" or "inherit"');
  errs.push(...extraServerErrors(c.agent.extraMcpServers));
  if (!["keep", "close", "delete"].includes(c.agent.closeSessions)) errs.push('agent.closeSessions must be "keep", "close" or "delete"');
  if (!ENGINES.includes(c.tts.engine)) errs.push(`tts.engine must be one of ${ENGINES.map(e => `"${e}"`).join(", ")}`);
  if (!(c.tts.firstChunkMs >= 300 && c.tts.firstChunkMs <= 10_000)) errs.push("tts.firstChunkMs must be 300 to 10000");
  const q = c.tts.qwen;
  if (!["0.6B", "1.7B"].includes(q.model)) errs.push('tts.qwen.model must be "0.6B" or "1.7B"');
  for (const l of ["de", "en"] as const)
    if (!QWEN_SPEAKERS.includes(q.speaker?.[l])) errs.push(`tts.qwen.speaker.${l} must be one of ${QWEN_SPEAKERS.join(", ")}`);
  if (!Number.isInteger(q.pool) || q.pool < 0 || q.pool > 4) errs.push("tts.qwen.pool must be 0 (one per device, at most 2) to 4");
  if (!(q.chunkMs >= 80 && q.chunkMs <= 2000)) errs.push("tts.qwen.chunkMs must be 80 to 2000");
  if (q.clone.audio && q.clone.consent !== true)
    errs.push("tts.qwen.clone: set consent to true to confirm you have the permission of the person whose voice this is; never clone a voice without it");
  if (!["low", "normal", "balanced"].includes(c.tts.fishaudio.latency)) errs.push('tts.fishaudio.latency must be "low", "normal" or "balanced"');
  if (!/^[A-Za-z0-9]{8,64}$/.test(c.tts.elevenlabs.voiceId)) errs.push("tts.elevenlabs.voiceId must be an ElevenLabs voice id (letters and digits)");
  if (c.tts.fishaudio.referenceId && !/^[A-Za-z0-9_-]{8,64}$/.test(c.tts.fishaudio.referenceId)) errs.push("tts.fishaudio.referenceId must be a Fish Audio voice model id");
  for (const [k, v] of Object.entries({ "tts.elevenlabs.baseUrl": c.tts.elevenlabs.baseUrl, "tts.fishaudio.baseUrl": c.tts.fishaudio.baseUrl }))
    if (!/^https:\/\/[^/\s]+$|^http:\/\/(?:127\.0\.0\.1|localhost)(?::\d+)?$/.test(v)) errs.push(`${k} must be an https:// origin`);
  if (!Number.isFinite(c.tts.rate) || c.tts.rate < 0 || c.tts.rate > 400) errs.push("tts.rate must be 0 (the voice's own) or words per minute up to 400");
  for (const [k, v] of Object.entries({ "look.eyeColor": c.look.eyeColor, "look.accentColor": c.look.accentColor }))
    if (!/^#[0-9a-f]{6}$/i.test(String(v))) errs.push(`${k} must be a colour like #39FF14`);
  if (!(c.approvals.timeoutSeconds >= 5 && c.approvals.timeoutSeconds <= 600)) errs.push("approvals.timeoutSeconds must be 5 to 600");
  if (!Array.isArray(c.approvals.touchOnly)) errs.push("approvals.touchOnly must be a list of tool kinds");
  if (!(c.agent.idleStopMinutes >= 0)) errs.push("agent.idleStopMinutes must be 0 (never) or more");
  for (const [k, v] of Object.entries({ "stt.pool": c.stt.pool, "tts.pool": c.tts.pool }))
    if (!Number.isInteger(v) || v < 0 || v > 8) errs.push(`${k} must be 0 (one per device) to 8`);
  if (!(c.duplicateWake.windowMs >= 0 && c.duplicateWake.windowMs <= 5000)) errs.push("duplicateWake.windowMs must be 0 (off) to 5000");
  if (typeof c.wakeVerify.enabled !== "boolean") errs.push("wakeVerify.enabled must be true or false");
  if (!(c.wakeVerify.timeoutMs >= 200 && c.wakeVerify.timeoutMs <= 5000)) errs.push("wakeVerify.timeoutMs must be 200 to 5000");
  if (!(c.meeting.maxMinutes >= 1 && c.meeting.maxMinutes <= 600)) errs.push("meeting.maxMinutes must be 1 to 600");
  if (!(c.meeting.chunkSeconds >= 5 && c.meeting.chunkSeconds <= 120)) errs.push("meeting.chunkSeconds must be 5 to 120");
  const vad = c.vad;
  if (!["auto", "energy"].includes(vad.engine)) errs.push('vad.engine must be "auto" (Silero and Smart Turn when the models are installed) or "energy"');
  for (const [k, x] of Object.entries({ speechThreshold: vad.speechThreshold, silenceThreshold: vad.silenceThreshold, turnThreshold: vad.turnThreshold }))
    if (!(typeof x === "number" && x > 0 && x < 1)) errs.push(`vad.${k} must be a probability between 0 and 1`);
  if (!(vad.silenceThreshold <= vad.speechThreshold)) errs.push("vad.silenceThreshold must not be above vad.speechThreshold");
  if (!(vad.pauseMs >= 64 && vad.pauseMs <= vad.maxPauseMs)) errs.push("vad.pauseMs must be 64 or more and not above vad.maxPauseMs");
  if (!(vad.maxPauseMs <= 10_000)) errs.push("vad.maxPauseMs must be 10000 or less");
  if (!(vad.maxTurnSeconds > 0 && vad.maxTurnSeconds <= 60 && vad.noSpeechSeconds > 0 && vad.endSilenceMs > 0 && vad.minSpeechMs >= 0)) errs.push("vad.maxTurnSeconds (up to 60), vad.noSpeechSeconds and vad.endSilenceMs must be positive");
  for (const [k, v] of Object.entries({ port: c.port, mcpPort: c.mcpPort }))
    if (!Number.isInteger(v) || v < 0 || v > 65535) errs.push(`${k} must be a port number`);   // 0: any free port (tests)
  if (errs.length) throw new Error("config: " + errs.join("; "));
  return c;
}

// Reads <dataDir>/config.json (OPENHOMEHUB_DATA overrides the data directory, OPENHOMEHUB_CONFIG the file; the old
// DESK_ORB_* names still work, names.ts).
export function loadConfig(env = process.env): Config {
  const dataDir = resolve(envVar("DATA", env) || DEFAULT_DATA_DIR);
  const file = envVar("CONFIG", env) || join(dataDir, "config.json");
  let raw: unknown;
  try { raw = JSON.parse(readFileSync(file, "utf8")); }
  catch (e) { throw new Error(`cannot read ${file}: ${(e as Error).message} (copy relay/config.example.json there)`); }
  const c = merge(defaults(dataDir), raw);
  c.dataDir = dataDir;
  c.file = file;
  c.agent = resolveAgent(c.agent);
  return validate(normalize(c));
}
