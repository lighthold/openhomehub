// OpenHomeHub relay: a local service between the devices on the LAN and the agent of your choice.
//   node src/main.ts            (config: <data dir>/config.json; data dir: OPENHOMEHUB_DATA or ~/Library/Application Support/openhomehub)
// Logs are JSON lines: events, codes and timings only (see device.ts); every line about a device names it ("dev"). They go to stdout, or to the file OPENHOMEHUB_LOG
// (the launchd agent sets ~/Library/Logs/openhomehub/relay.log), which is moved to relay.log.1 at 10 MB.
// An install from before the rename (Desk Orb) is moved over on the first start (names.ts): event "renamed_dir".
import { randomBytes } from "node:crypto";
import { appendFileSync, chmodSync, existsSync, mkdirSync, renameSync, statSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { AgentMonitor, defaultServiceFile, relayDirs } from "./agentmonitor.ts";
import { Advert } from "./advertise.ts";
import { WakeArbiter } from "./arbiter.ts";
import { pairDevice, unpairDevice } from "./configfile.ts";
import { devicesOf, loadConfig, type Config } from "./config.ts";
import { PROTOCOL, type DeviceSession, type Deps } from "./device.ts";
import { Firmware } from "./firmware.ts";
import { PROJECT_OTA_PUBKEY } from "./projectkey.ts";
import { Updates } from "./updates.ts";
import { BotRegistry, DEFAULT_BOT } from "./bots.ts";
import { BotDiscovery, opencodeConfigPaths, probeAgents } from "./discovery.ts";
import { Household } from "./household.ts";
import { loadKey } from "./otasign.ts";
import { CONTROL_TOKEN_FILE, identityOf, Pairing, type Identity } from "./pairing.ts";
import { PersonalSamples } from "./wakeclips.ts";
import { defaultModel, scriptTrainer, WAKE_KEY_FILE } from "./wakeword.ts";
import { startMcp } from "./mcp.ts";
import { envVar, migrateLegacyDirs, tilde } from "./names.ts";
import { personal } from "./personal.ts";
import { poolSize } from "./pool.ts";
import { createServer } from "./server.ts";
import { SttPool } from "./stt.ts";
import { elevenLabs, fishAudio, KEY_ENV, readKey, redact, type CloudEngine, type Vendor } from "./cloudtts.ts";
import { QwenEngine, QwenHelper } from "./qwen.ts";
import { qwenCommand } from "./qwenmodels.ts";
import { AutoTts, buildSpeechd, installedVoices, type Engine } from "./tts.ts";
import { TurnDetection } from "./turnmodels.ts";

const LOG_FILE = envVar("LOG"), LOG_MAX = 10 * 1024 * 1024;
let logWrites = 0;
export const log = (ev: object) => {
  const line = JSON.stringify({ t: new Date().toISOString(), ...ev }) + "\n";
  if (!LOG_FILE) { process.stdout.write(line); return; }
  try {
    if (logWrites++ % 200 === 0) {
      mkdirSync(dirname(LOG_FILE), { recursive: true });
      try { if (statSync(LOG_FILE).size > LOG_MAX) renameSync(LOG_FILE, LOG_FILE + ".1"); } catch { /* no file yet */ }
    }
    appendFileSync(LOG_FILE, line, { mode: 0o600 });
  } catch { process.stdout.write(line); }
};

export type Relay = { household: Household; devices: DeviceSession[]; device: DeviceSession; stt: SttPool; tts: AutoTts; turn: TurnDetection; qwen: QwenEngine | null;
                      close(): Promise<void>; port: number; mcpUrl: string; ttsReady: Promise<boolean> };

// Starts everything; `debug` hooks are for the smoke test only.
export async function startRelay(cfg: Config, debug?: Deps["debug"]): Promise<Relay> {
  const firmware = new Firmware(join(cfg.dataDir, "firmware"));
  const n = devicesOf(cfg).length;
  // Speech helpers: one per device (or stt.pool / tts.pool), so devices do not wait for each other.
  const stt = SttPool.hex(cfg.stt, poolSize(cfg.stt.pool, n), log);
  const tts = new AutoTts(() => ({ engine: cfg.tts.engine, voices: cfg.tts.voices, speakers: cfg.tts.qwen.speaker, rate: cfg.tts.rate }), log,
                          undefined, { firstChunkMs: cfg.tts.firstChunkMs });
  const qwen = setupVoices(cfg, tts, n, log);
  const mcpUrl = `http://127.0.0.1:${cfg.mcpPort}/mcp`;
  // End of speech: Silero VAD and Smart Turn, loaded once for every device; the energy detector until they are loaded
  // (about 0.1 s) or when they are missing.
  const turn = new TurnDetection(cfg.vad, join(cfg.dataDir, "models"), log);
  void turn.start();
  // Bots and their wake words (bots.ts). The wake-model key signs what devices load; without it no model goes out.
  const botsDir = join(cfg.dataDir, "bots"), modelsDir = join(botsDir, "models");
  // Personal recordings (wakeclips.ts): only with consent (bots.personalSamples); turned off, they are deleted.
  const samples = new PersonalSamples(join(cfg.dataDir, "wakeword", "personal"));
  if (!cfg.bots.personalSamples && existsSync(samples.dir)) { samples.dropAll(); log({ ev: "wake_clips_deleted" }); }
  let registry: BotRegistry | undefined, discovery: BotDiscovery | null = null;
  let household: Household | undefined, identity: Identity | undefined;
  try {
    const { key, created } = loadKey(WAKE_KEY_FILE(), true);
    if (created) log({ ev: "wake_key_created" });
    identity = identityOf(key);   // the same key proves the relay to paired devices (pairing.ts)
    registry = new BotRegistry({
      dir: botsDir, defaultModel: defaultModel(modelsDir, key, DEFAULT_BOT), defaultLanguage: cfg.defaultLanguage,
      train: scriptTrainer({ command: cfg.bots.trainCommand, home: join(cfg.dataDir, "wakeword"), modelsDir, quick: cfg.bots.quickTraining, log,
                             personal: agent => cfg.bots.personalSamples ? samples.trainingDir(agent) : null }, () => key),
      emit: e => household?.botEvent(e),
    });
    if (!cfg.bots.enabled) registry.sync([]);
  } catch (e) { log({ ev: "bots_unavailable", err: (e as Error).message.slice(0, 160) }); }
  household = new Household({
    bots: registry, samples: cfg.bots.personalSamples ? samples : undefined, onAgents: found => discovery?.report(found),
    cfg, firmware, log, mcpUrl, debug, voices: installedVoices, endpointer: onEvent => turn.create(onEvent),
    engines: () => tts.available(), rateWorks: (e: Engine) => e !== "qwen" || (cfg.tts.qwen.model === "1.7B" && !cfg.tts.qwen.clone.audio),
    stt: id => stt.forDevice(id),
    tts: (id, settings) => tts.forDevice(id, settings),
    arbiter: new WakeArbiter(cfg.duplicateWake.windowMs, log),
  });
  const mcp = await startMcp(household.route, cfg.mcpPort, log);
  // Pairing (pairing.ts): devices without a token get one once the owner confirms the code they show. Needs the
  // identity key; without it devices keep their built-in tokens and nothing pairs.
  const h = household;
  const pairing = identity ? new Pairing({
    identity, log,
    add: d => {
      const { entry, replaced } = pairDevice(cfg, d);
      const dev = devicesOf(cfg).find(x => x.token === entry.token)!;
      h.add(dev);
      return { token: entry.token, id: dev.id, name: dev.name, replaced };
    },
  }) : null;
  const controlToken = pairing ? writeControlToken(cfg.dataDir) : "";
  // Release updates (updates.ts): only with the control route, through which the owner agrees.
  const updates = pairing && cfg.updates.check && PROJECT_OTA_PUBKEY ? new Updates({
    repo: cfg.updates.repo, key: Buffer.from(PROJECT_OTA_PUBKEY, "hex"), firmware, available: new Firmware(join(cfg.dataDir, "firmware", "available")),
    devices: () => household.firmwareOf(), auto: cfg.updates.auto, log,
    notify: (board, version) => household.updateNotice(board, version, cfg.defaultLanguage), offer: () => household.offerFirmware(),
  }) : null;
  if (!updates) log({ ev: "updates_off", why: !cfg.updates.check ? "config" : !PROJECT_OTA_PUBKEY ? "no_project_key" : "no_pairing" });
  updates?.start();
  const server = createServer(cfg, household, firmware, log, pairing && identity ? {
    pairing, identity, controlToken, updates: updates ?? undefined,
    unpair: async id => { const gone = unpairDevice(cfg, id); if (!gone) return false; await h.remove(id); log({ ev: "unpaired", dev: id }); return true; },
  } : undefined);
  await new Promise<void>((res, rej) => { server.once("error", rej); server.listen(cfg.port, cfg.host, () => res()); });
  const port = (server.address() as { port: number }).port;
  const advert = cfg.advertise && identity && cfg.host !== "127.0.0.1" ? new Advert({ name: "OpenHomeHub", port, log,
    txt: { v: String(PROTOCOL), path: "/ws", pair: "/pair", id: identity.fp } }) : null;
  advert?.start();
  if (!household.members.length) log({ ev: "no_devices", hint: "pair a device: npm run pair -- <code> --name <name>" });
  log({ ev: "relay_started", port, mcp: mcpUrl, agent: cfg.agent.command[0], session: cfg.agent.session,
        mcp_scope: cfg.agent.mcpScope, extra_mcp: cfg.agent.extraMcpServers.length,
        devices: household.members.map(m => m.dev.id), stt_helpers: stt.size, tts_helpers: poolSize(cfg.tts.pool, n),
        tts_engine: cfg.tts.engine, qwen_helpers: qwen?.helpers.length ?? 0 });
  // Qwen loads its model now when a device speaks with it (or with a cloud voice, which falls back to it); else with the
  // first sentence that asks for it.
  if (qwen && household.members.some(m => personal(cfg, m.store).engine !== "macos")) qwen.ready();
  if (registry && cfg.bots.enabled) {
    const reg = registry;
    discovery = new BotDiscovery({ probe: () => probeAgents(cfg.agent), onFound: f => reg.sync(f), log, paths: opencodeConfigPaths(process.env, cfg.agent.env) });
    void discovery.start();
  }
  // Load the speech model now, so the first question does not wait for it.
  stt.start().then(() => log({ ev: "stt_ready", model: cfg.stt.model, helpers: stt.size }), e => log({ ev: "stt_unavailable", err: (e as Error).message.slice(0, 160) }));
  // The fast voice: build the speech helper once (swiftc) and load the voices, in the background; `say` until then.
  const ttsReady = cfg.tts.sayOnly ? Promise.resolve(false)
    : buildSpeechd(join(cfg.dataDir, "bin")).then(bin => tts.useSpeechd(bin ? [bin] : null, poolSize(cfg.tts.pool, n)));
  const monitor = cfg.agentMonitor.enabled ? startMonitor(cfg, household) : null;
  const devices = household.sessions();
  return {
    household, devices, device: devices[0], stt, tts, turn, qwen, port, mcpUrl, ttsReady,
    async close() {
      monitor?.stop();
      advert?.stop(); pairing?.close(); updates?.stop();
      server.closeAllConnections(); server.close(); mcp.closeAllConnections(); mcp.close();
      discovery?.close(); registry?.close();
      await household.close(); await stt.close(); tts.close(); await turn.close();
    },
  };
}

// The agent monitor (agentmonitor.ts) on the devices agentMonitor.devices names (all when empty).
function startMonitor(cfg: Config, household: Household): AgentMonitor {
  const am = cfg.agentMonitor;
  const targets = () => am.devices.length ? [...new Set(am.devices.flatMap(t => household.match(t).map(m => m.dev.id)))] : household.members.map(m => m.dev.id);
  const monitor = new AgentMonitor({
    serviceFile: am.serviceFile || defaultServiceFile(), keepDoneMinutes: am.keepDoneMinutes, lang: cfg.defaultLanguage, log,
    ignore: relayDirs([cfg.dataDir, cfg.agent.cwd]),
    show: s => { if (s) household.screens.set(targets(), s, "monitor"); else household.screens.remove(targets(), "agents", "monitor"); },
  });
  monitor.start();
  log({ ev: "agent_monitor", state: "started", devices: targets().length });
  return monitor;
}

// The control token the pair script presents (server.ts POST /pair): new at every start, readable only by the owner.
function writeControlToken(dataDir: string): string {
  const token = randomBytes(24).toString("base64url"), file = join(dataDir, CONTROL_TOKEN_FILE);
  mkdirSync(dataDir, { recursive: true, mode: 0o700 });
  writeFileSync(file, token + "\n", { mode: 0o600 });
  chmodSync(file, 0o600);
  return token;
}

// The engines besides the macOS voices: Qwen when it is installed (scripts/install-qwen.sh), and each cloud voice whose
// API key is in the environment or the keychain. Returns the Qwen engine, or null.
export function setupVoices(cfg: Config, tts: AutoTts, devices: number, log: (ev: object) => void,
                            keys: (v: Vendor) => string | null = v => readKey(v)?.key ?? null): QwenEngine | null {
  const cloud: CloudEngine[] = [];
  for (const [v, make] of [["elevenlabs", elevenLabs], ["fishaudio", fishAudio]] as const) {
    const e = make(cfg.tts[v] as never, () => keys(v));
    if (e.ready()) { tts.useEngine(v, e); cloud.push(e); log({ ev: "tts_engine", engine: v, key: "found" }); }
    else if (cfg.tts.engine === v) log({ ev: "tts_engine", engine: v, key: "missing", hint: `${KEY_ENV[v]} or the keychain` });
  }
  tts.redact = s => redact(cloud.reduce((x, e) => e.redact(x), s));
  const q = cfg.tts.qwen, clone = q.clone.audio ? { audio: q.clone.audio, text: q.clone.text } : null;
  const c = qwenCommand(cfg.dataDir, q.model, clone, q.chunkMs);
  if ("missing" in c) { log({ ev: "tts_engine", engine: "qwen", available: false, why: c.missing }); return null; }
  const size = q.pool > 0 ? q.pool : Math.max(1, Math.min(2, devices));
  const engine = new QwenEngine(Array.from({ length: size }, (_, i) => new QwenHelper(c.command, e => log({ ...e, helper: i }))),
                                q.model === "1.7B" && !clone, e => log({ ev: "tts_engine", engine: "qwen", model: c.model, helpers: size, ...e }));
  tts.useEngine("qwen", engine);
  return engine;
}

if (import.meta.main) {
  let cfg: Config;
  try { for (const m of migrateLegacyDirs()) log({ ev: "renamed_dir", from: tilde(m.from), to: tilde(m.to) }); }
  catch (e) { log({ ev: "renamed_dir_failed", err: (e as Error).message.slice(0, 160) }); }
  try { cfg = loadConfig(); } catch (e) { process.stderr.write((e as Error).message + "\n"); process.exit(78); }   // EX_CONFIG: launchd keeps retrying
  const relay = await startRelay(cfg);
  const stop = async (sig: string) => { log({ ev: "relay_stopping", sig }); await relay.close(); process.exit(0); };
  process.on("SIGTERM", () => { void stop("SIGTERM"); });
  process.on("SIGINT", () => { void stop("SIGINT"); });
}
