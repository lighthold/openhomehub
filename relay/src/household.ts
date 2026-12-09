// The household: every configured device (config.json devices) with its own session, agent, state and MCP token, all
// served at once. A Cube in the kitchen and an Orb Mini in the kids' room can ask at the same moment and neither waits.
//
// Per device: its WebSocket session (device.ts), its agent process and conversation (brain.ts; started with the first
// turn, stopped after agent.idleStopMinutes without one), its state in <data>/devices/<id>/state.json (hello, alarms,
// timer, saved agent session, personal settings, MCP token), its approvals, meeting and notifications. Its MCP token
// binds the device tools to it: the agent of the kitchen can only set the kitchen's timer.
// Shared: the notes folder (each note says which device took it), the speech helpers (a pool, stt.ts and tts.ts), the
// firmware store, Home Assistant (reached through each device), the config.
// Opt-in: devices with the same conversationGroup share one agent and conversation (an open-plan space); their turns
// take turns, and the group's MCP token binds the tools to the device whose turn is running.
// Extra screens (screens.ts): one board for the household; the agent's tools, the HTTP API (screenapi.ts) and the agent
// monitor name devices by name, room, id or "all" (match).
import { randomBytes } from "node:crypto";
import { readFileSync } from "node:fs";
import type { WebSocket } from "ws";
import type { WakeArbiter } from "./arbiter.ts";
import { BotRouter, DEFAULT_BOT, type BotEvent, type BotRegistry, type Found, wakeLimit } from "./bots.ts";
import { AcpBrain, type Brain, type TurnHooks } from "./brain.ts";
import { devicesOf, type AgentConfig, type Config, type Device } from "./config.ts";
import { DeviceSession, type Deps, type Household as HouseholdView, type WakeReport } from "./device.ts";
import type { Firmware } from "./firmware.ts";
import { DEFAULT_BOARD, newer, safeEqual } from "./logic.ts";
import type { Route, ToolHost } from "./mcp.ts";
import { Notes, slug } from "./notes.ts";
import { personal } from "./personal.ts";
import { runScreenTool, ScreenBoard } from "./screens.ts";
import { deviceStateFile, migrateState, Store } from "./store.ts";
import type { Transcriber } from "./stt.ts";
import type { AnnounceResult, DeviceSummary } from "./tools.ts";
import type { Synthesizer, VoiceSettings } from "./tts.ts";
import type { ClipKind, PersonalSamples } from "./wakeclips.ts";

// wake: the wake-word models the device reported (loaded ids, its slot count) and the bots it could not take.
export type Member = { dev: Device; store: Store; session: DeviceSession; brain: Brain; router: BotRouter | null; host: ToolHost; log(ev: object): void;
                       wake: { loaded: Set<string>; slots?: number; skipped: string } };
type Group = { name: string; brain: BotRouter; token: string; current: Member | null; members: Member[] };
type BrainOpts = ConstructorParameters<typeof AcpBrain>[1];

export type BrainOptions = BrainOpts;
export type HouseholdDeps = {
  cfg: Config; firmware: Firmware; log(ev: object): void;
  stt(id: string): Transcriber;                                 // one device's view of the speech-to-text pool
  tts(id: string, settings: VoiceSettings): Synthesizer;         // one device's view of the voice pool
  mcpUrl: string;
  arbiter?: WakeArbiter;
  voices?: Deps["voices"]; debug?: Deps["debug"];
  engines?: Deps["engines"]; rateWorks?: Deps["rateWorks"];     // the voice engines set up here (tts.ts AutoTts)
  endpointer?: Deps["endpointer"];                              // the shared end-of-speech models (turnmodels.ts)
  // owner: device id or "group:<name>", with "#<agent>" for a bot's brain; tests pass fakes
  makeBrain?(agent: AgentConfig, opts: BrainOpts, owner: string): Brain;
  bots?: BotRegistry;                                           // the bots and their wake-word models (bots.ts)
  samples?: PersonalSamples;                                    // bots.personalSamples on: the recordings (wakeclips.ts)
  onAgents?(found: Found[]): void;                              // agents a running device agent reported (discovery.ts)
};

const ALL = new Set(["all", "alle", "everyone", "everywhere", "überall", "ueberall", "every device", "alle geräte"]);
// "dem Kinderzimmer", "the kitchen", "in der Küche" -> the name itself.
const bare = (s: string) => slug(s.trim().replace(/^(?:(?:in|im|to|zu|zum|zur)\s+)?(?:the|dem|den|der|die|das|des)\s+/i, "").replace(/^(?:im|ins|zum|zur)\s+/i, ""));

export class Household implements HouseholdView {
  readonly members: Member[] = [];
  readonly screens: ScreenBoard;
  private groups = new Map<string, Group>();
  private d: HouseholdDeps;
  constructor(d: HouseholdDeps) {
    this.d = d;
    this.screens = new ScreenBoard(() => this.members.map(m => ({ id: m.dev.id, name: m.dev.name, online: () => m.session.online(),
      caps: () => m.session.screenCaps, send: (msg: object) => m.session.send(msg) })), d.log);
    const { cfg } = d, devices = devicesOf(cfg);
    if (devices.length && migrateState(cfg.dataDir, devices[0].id)) d.log({ ev: "state_migrated", dev: devices[0].id });
    const notes = new Notes(cfg.notes.dir, cfg.timezone);
    // One device's member: at start for each configured device, and later for one that pairs (add()).
    const addOne = (dev: Device, i: number) => {
      const log = (ev: object) => d.log({ dev: dev.id, ...ev });
      const store = new Store(deviceStateFile(cfg.dataDir, dev.id));
      if (!store.data.mcpToken) store.update(s => { s.mcpToken = randomBytes(24).toString("base64url"); });
      store.flush();
      // Persistent mode: a session id set for this device, else agent.sessionId for the first device (as before).
      const sessionId = dev.sessionId || (i === 0 ? cfg.agent.sessionId : "");
      const opts = (token: string, store: Store, log: (ev: object) => void, bot: string): BrainOpts => ({
        idleMs: cfg.conversationIdleSeconds * 1000, stopMs: cfg.agent.idleStopMinutes * 60_000,
        mcp: { url: d.mcpUrl, token },
        savedSession: () => (bot === DEFAULT_BOT ? store.data.agentSession : store.data.botSessions?.[bot]) ?? "",
        saveSession: id => store.update(s => {
          if (bot === DEFAULT_BOT) s.agentSession = id || undefined;
          else { s.botSessions ??= {}; if (id) s.botSessions[bot] = id; else delete s.botSessions[bot]; }
        }),
        log: bot === DEFAULT_BOT ? log : (ev: object) => log({ bot, ...ev }),
        agents: found => d.onAgents?.(found),
      });
      const make = d.makeBrain ?? ((a: AgentConfig, o: BrainOpts) => new AcpBrain(a, o));
      // One brain per bot (bots.ts BotRouter): the default bot is the orb agent with this device's session settings; a
      // bot's brain runs the bot's agent, with sessions of its own.
      const router = (token: string, store: Store, log: (ev: object) => void, owner: string) => new BotRouter(bot => bot === DEFAULT_BOT
        ? make({ ...cfg.agent, sessionId }, opts(token, store, log, bot), owner)
        : make({ ...cfg.agent, sessionId: "", bot }, opts(token, store, log, bot), `${owner}#${bot}`));
      let brain: Brain, own: BotRouter | null = null;
      const m = {} as Member;
      if (dev.conversationGroup) {
        let g = this.groups.get(dev.conversationGroup);
        if (!g) {
          const token = randomBytes(24).toString("base64url"), glog = (ev: object) => d.log({ group: dev.conversationGroup, ...ev });
          g = { name: dev.conversationGroup, token, current: null, members: [], brain: router(token, store, glog, `group:${dev.conversationGroup}`) };
          this.groups.set(g.name, g);
        }
        const group = g;
        group.members.push(m);
        // The group's turns run one after another; while one runs, the group's tools act on its device.
        brain = {
          turn: (input, hooks: TurnHooks, signal) => group.brain.turn(input, { ...hooks, onStart: () => { group.current = m; hooks.onStart?.(); } }, signal),
          endConversation: () => group.brain.endConversation(),
          newConversation: () => group.brain.newConversation?.() ?? group.brain.endConversation().then(() => true),
          close: async () => {},
        };
      } else brain = own = router(store.data.mcpToken!, store, log, dev.id);
      const session = new DeviceSession({
        cfg, store, firmware: d.firmware, stt: d.stt(dev.id), brain, tts: d.tts(dev.id, () => { const p = personal(cfg, store); return { engine: p.engine, voices: p.voices, speakers: p.speakers, rate: p.rate }; }),
        log: d.log, id: dev.id, name: dev.name, room: dev.room, household: this, arbiter: d.arbiter, notes, voices: d.voices, debug: d.debug,
        engines: d.engines, rateWorks: d.rateWorks,
        endpointer: d.endpointer, sharedConversation: !!dev.conversationGroup,
        wake: d.bots ? { report: r => this.wakeReport(m, r), bot: agent => this.wakeBot(m, agent) } : undefined,
      });
      Object.assign(m, { dev, store, session, brain, router: own, log, wake: { loaded: new Set<string>(), skipped: "" },
        host: { list: () => session.tools(), call: (n: string, a: Record<string, unknown>) => session.callTool(n, a), log } satisfies ToolHost });
      this.members.push(m);
    };
    devices.forEach(addOne);
    this.addOne = addOne;
  }
  private addOne: (dev: Device, i: number) => void;

  // A device that just paired (pairing.ts; configfile.ts already wrote it into config.json and cfg.devices): a new
  // member, or for a device paired again the new token on its member, whose old connection is closed.
  add(dev: Device): Member {
    const had = this.byId(dev.id);
    if (had) {
      had.dev.token = dev.token; had.dev.name = dev.name; had.dev.room = dev.room;
      had.session.disconnect("paired again");
      return had;
    }
    this.addOne(dev, this.members.length);
    return this.members.at(-1)!;
  }
  // An unpaired device: its connection closes and its token stops working at once; its agent stops.
  async remove(id: string): Promise<boolean> {
    const m = this.byId(id);
    if (!m) return false;
    this.members.splice(this.members.indexOf(m), 1);
    for (const g of this.groups.values()) g.members = g.members.filter(x => x !== m);
    m.dev.token = "";
    await m.session.stopMeeting("unpaired", false).catch(() => {});
    m.session.disconnect("unpaired");
    m.session.close();
    await m.brain.close();
    m.store.flush();
    return true;
  }

  // The device a token belongs to. Compares every token, so timing does not tell which one matched.
  byToken(token: string): Member | null {
    let hit: Member | null = null;
    for (const m of this.members) if (safeEqual(m.dev.token, token)) hit = m;
    return hit;
  }
  byId(id: string): Member | undefined { return this.members.find(m => m.dev.id === id); }
  sessions(): DeviceSession[] { return this.members.map(m => m.session); }
  attach(ws: WebSocket, token: string) {
    const m = this.byToken(token);
    if (!m) { try { ws.close(1008, "unknown device"); } catch { /* gone */ } return; }
    m.session.attach(ws, token);
  }

  // MCP: a device's token gives its tools; a conversation group's token the tools of the device whose turn runs.
  route: Route = token => {
    let host: ToolHost | null = null;
    for (const m of this.members) if (safeEqual(m.store.data.mcpToken ?? "", token)) host = m.host;
    for (const g of this.groups.values()) if (safeEqual(g.token, token)) host = (g.current ?? g.members[0]).host;
    return host;
  };
  mcpToken(id: string): string { return this.byId(id)?.store.data.mcpToken ?? ""; }

  devices(self: string): DeviceSummary[] {
    return this.members.map(m => ({ id: m.dev.id, name: m.dev.name, room: m.dev.room, online: m.session.online(), self: m.dev.id === self }));
  }
  // The devices a name, a room, an id or "all" names.
  match(target: string): Member[] {
    const t = target.trim().toLowerCase(), key = bare(target);
    const all = ALL.has(t);
    return this.members.filter(m => all || (key && (slug(m.dev.name) === key || slug(m.dev.room) === key || m.dev.id === key)));
  }
  // Release updates (updates.ts): the devices that said hello, with their board and firmware version, and a card on
  // those of one board that run an older version than a release waiting for the owner.
  firmwareOf(): { board: string; fw: string }[] {
    return this.members.filter(m => m.store.data.device.fw).map(m => ({ board: m.store.data.device.board ?? DEFAULT_BOARD, fw: m.store.data.device.fw! }));
  }
  updateNotice(board: string, version: string, lang: "de" | "en") {
    const title = lang === "de" ? `Update ${version} verfügbar` : `Update ${version} available`;
    const body = lang === "de" ? "Zum Installieren am Mac im Ordner relay: npm run update -- --install"
                               : "To install it, run this on the Mac in the relay folder: npm run update -- --install";
    for (const m of this.members) {
      const d = m.store.data.device;
      if ((d.board ?? DEFAULT_BOARD) === board && d.fw && newer(version, d.fw)) m.session.notify(title, body, "normal");
    }
  }
  // Speaks and shows a short message on the devices a name, a room or "all" names, never on the one that asked. It is a
  // notification there (a card, read out once that device is free), never an approval.
  announce(from: string, target: string, text: string): AnnounceResult {
    const hits = this.match(target);
    const others = hits.filter(m => m.dev.id !== from);
    const sender = this.byId(from)?.dev.name ?? from, out: AnnounceResult = { sent: [], offline: [], unknown: !hits.length };
    for (const m of others) {
      const online = m.session.online();
      m.session.notify(sender, text, "high", { speak: true });
      (online ? out.sent : out.offline).push(m.dev.name);
    }
    this.d.log({ ev: "announce", dev: from, to: others.length, offline: out.offline.length });
    return out;
  }

  // ---- extra screens (screens.ts) ----
  screenHello(self: string) { this.screens.hello(self); }
  screenApi() { return { board: this.screens, match: (target: string) => this.match(target).map(m => m.dev.id) }; }
  screenAsk(self: string, screen: string, button: number) { return this.screens.ask(self, screen, button); }
  // A tool call of the agent on device `self`: an empty target is that device.
  screenTool(self: string, name: string, args: Record<string, unknown>) {
    return runScreenTool(name, args, self, { board: this.screens, match: (from, target) => {
      if (!target.trim()) return [from];
      const hits = this.match(target).map(m => m.dev.id);
      return hits.length ? hits : null;
    } });
  }

  // ---- bots and wake words ----
  // Tells a device which wake-word models to hold: the bots it may wake that have a model, up to its limit.
  syncWake(m: Member) {
    const reg = this.d.bots;
    if (!reg || !m.session.online()) return;
    const limit = wakeLimit(m.store.data.device.board ?? "orb", m.wake.slots);
    const { models, skipped } = reg.wantFor(m.dev.id, m.dev.bots, limit, m.wake.loaded);
    m.session.sendWakeModels(models, limit, !!this.d.samples);
    const key = skipped.join(", ");
    if (key !== m.wake.skipped) {
      m.wake.skipped = key;
      if (skipped.length) { m.log({ ev: "wake_limit", dev: m.dev.id, max: limit, skipped: skipped.length }); m.session.tooManyBots(limit, skipped); }
    }
  }
  private wakeReport(m: Member, r: WakeReport) {
    const reg = this.d.bots!;
    m.wake.loaded = new Set(r.loaded);
    if (r.slots !== undefined) m.wake.slots = r.slots;
    for (const f of r.failed) m.log({ ev: "wake_model_failed", dev: m.dev.id, bot: reg.botOfModel(f.id) ?? "?", err: f.err });
    // A bot is active on a device only once the device loaded its model: then it says so there.
    for (const b of reg.confirm(m.dev.id, m.wake.loaded)) {
      m.log({ ev: "bot_ready", dev: m.dev.id, bot: b.agent });
      if (!b.builtin) m.session.botReady(b.wake);
    }
    this.syncWake(m);
  }
  private wakeBot(m: Member, agent: string): { agent: string; wake: string; phrase: string } | null {
    const b = this.d.bots?.get(agent);
    if (!b || (!b.builtin && m.dev.bots && !m.dev.bots.includes(agent))) return null;
    const here = [...b.models].reverse().find(x => m.wake.loaded.has(x.id));
    // The default bot keeps the device's own name; the phrase is what the model listens for ("Okay Nabu" for it).
    return here ? { agent, wake: b.builtin ? "" : here.wake, phrase: here.wake } : null;
  }
  // Events from the bot registry: new models go out, removed bots end their conversations everywhere.
  botEvent(e: BotEvent) {
    if (e.ev === "bots_changed") { for (const m of this.members) this.syncWake(m); return; }
    this.d.log(e);
    if (e.ev === "bot_removed" || e.ev === "bot_renamed") this.d.samples?.drop(e.agent);   // recordings of a word no longer used
    if (e.ev === "bot_removed") {
      for (const r of [...this.members.map(m => m.router), ...[...this.groups.values()].map(g => g.brain)]) void r?.drop(e.agent);
      for (const m of this.members) this.syncWake(m);
    }
  }
  // GET /ww/bin: only a model this device is meant to hold.
  wakeModel(token: string, id: string): { bytes: Uint8Array; sig: string } | null {
    const m = this.byToken(token), reg = this.d.bots;
    if (!m || !reg || !reg.wantFor(m.dev.id, m.dev.bots, Infinity, m.wake.loaded).models.some(x => x.id === id)) return null;
    const model = reg.model(id);
    try { return model ? { bytes: readFileSync(model.file), sig: model.sig } : null; } catch { return null; }
  }

  // POST /ww/clip: a recording of a real wake or a near miss of a bot this device holds (wakeclips.ts). Returns the
  // HTTP status. Enough new recordings of a bot start its retraining.
  wakeClip(token: string, kind: string, agent: string, pcm: Uint8Array): number {
    const m = this.byToken(token), reg = this.d.bots, s = this.d.samples;
    if (!m) return 401;
    if (!reg || !s) return 403;
    const b = reg.get(agent);
    if (!b || b.builtin || !this.wakeBot(m, agent)) return 404;
    const r = s.add(agent, kind as ClipKind, m.dev.id, pcm);
    if ("error" in r) return 400;
    m.log({ ev: "wake_clip", dev: m.dev.id, bot: agent, kind });
    const after = this.d.cfg.bots.personalRetrainAfter, fresh = s.count(agent, b.models.at(-1)?.at ?? "").fresh;
    if (after > 0 && fresh >= after && reg.retrain(agent)) m.log({ ev: "bot_retrain", bot: agent, clips: fresh });
    return 204;
  }

  offerFirmware() { for (const m of this.members) m.session.offerFirmware(); }
  // What each device reported in hello (GET /fw).
  reports() {
    return this.members.map(m => { const x = m.store.data.device; return { id: m.dev.id, name: m.dev.name, room: m.dev.room, online: m.session.online(), fw: x.fw ?? null, board: x.board ?? null, cam: x.cam ?? null }; });
  }
  async close() {
    await Promise.all(this.members.map(m => m.session.stopMeeting("relay_stopping", false).catch(() => {})));
    for (const m of this.members) m.session.close();
    await Promise.all([...this.members.map(m => m.brain.close()), ...[...this.groups.values()].map(g => g.brain.close())]);
    for (const m of this.members) m.store.flush();
    this.screens.close();
  }
}
