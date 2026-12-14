// One device's session: the WebSocket protocol, turn taking and paced speech.
//
// A spoken turn: the device streams mic audio after the wake word or a tap. The detector (smartturn.ts with Silero and
// Smart Turn, or the energy detector in vad.ts) finds the end of speech; the relay says "thinking" (the device stops
// its mic), Hex turns the audio into text, and either a voice command the relay handles itself (commands.ts: notes,
// meeting mode, name, colours, voice) or the agent (brain.ts) answers. Each finished sentence of an answer is rendered
// with a macOS voice (tts.ts) as soon as it is complete, so the next sentence renders while the one before plays, and
// the audio is paced to the device; "speaking" goes out with the first audio and "idle" after the last. A tap sends
// {"t":"cancel","seq":n}: everything stops, and the relay answers {"cancelled":n} instead of a state. The socket keeps
// the order, so everything the device receives before that answer was sent before the relay saw the cancel: the device
// drops states, {"listen"} and speech until it arrives (relay_client.cpp), and a turn it opens right after the cancel
// (the wake word said over a reply) is not ended by the cancelled turn's late "idle". Hello is answered with
// {"proto":6} so the device knows to wait for the answer (2 and up) and may send its pre-roll (3). A cancel without seq
// (firmware before this change) gets the old answer: "idle" when something ran. 4: the relay takes button presses on
// the extra screens it puts on a device whose hello says what it can show ("screens", screens.ts); a press starts a
// turn with the button's fixed question (ask), answered by the agent like a spoken one.
// 5: the relay pairs devices that have no token (pairing.ts: the /pair socket, GET /id); a device that knows it says
// "proto":5 in its hello. From 6, devices acknowledge alarms, timer, volume and advertised Matter switches (controls.ts).
// A wake-word turn from firmware that knows protocol 3 starts with the 1.5 s the device heard before its detection
// ({"t":"wake","bot","pre","det","rise"}, then `pre` bytes of it in the mic stream): the command starts where the name
// ended, not at the detection (preroll.ts), Silero is warmed on the wake word, the wake word's clarity goes to the
// duplicate-wake check (arbiter.ts), and with wakeVerify on, speech to text checks that the bot's name was said
// (verify.ts); a refusal sends the device back to idle without a word. A tap-started turn has no pre-roll.
// Turns the relay starts itself (the good-morning greeting after an alarm, a high-priority notification read out, the
// meeting summary) skip the listening part.
//
// While the agent works, the screen shows what it is doing ({"status":...}, from ACP tool calls and plan steps). A
// permission request the policy does not allow is put to the owner ({"approve":...}): a card with Allow and Deny on the
// touch boards, a spoken question, and the mic opens for a spoken yes or no ({"listen":true}). No answer within
// approvals.timeoutSeconds, no device, or a tap that cancels the turn: refused.
//
// One session per device of the household (household.ts gives each device its own session, agent, state, approvals,
// meeting and notifications). A second connection with the same token while the first one is open is held while the
// relay pings the first: if that answers within aliveTimeoutMs, the newcomer gets
// {"busy":{"reason":"token_in_use","retry":30}} and is closed with code 4409 (the firmware backs off, 3 s up to 30 s);
// if not (a device that rebooted leaves a dead connection behind), the newcomer replaces it. What the newcomer sent
// meanwhile (its hello) is replayed. Devices with other tokens have sessions of their own and never block each other.
// Logging: only events, sizes, codes and timings. Never what was said, the answer, notes, notifications, transcripts,
// pictures or Home Assistant text.
import { DeviceControls, type Control } from "./controls.ts";
import { writeFileSync } from "node:fs";
import { join } from "node:path";
import type { WebSocket } from "ws";
import { clarity, type Claim, type WakeArbiter } from "./arbiter.ts";
import type { ApprovalRequest, Brain } from "./brain.ts";
import { parseCommand, parseYesNo, type Command } from "./commands.ts";
import type { Config } from "./config.ts";
import type { Firmware } from "./firmware.ts";
import { activityText, approvalText, DEFAULT_BOARD, safeEqual, deviceBoard, detectLanguage, installedVersion, levelDb, newer, screenText, snapFrame, speakable, takeSentences, wav } from "./logic.ts";
import { MeetingRecorder, summaryPrompt } from "./meeting.ts";
import { Notes } from "./notes.ts";
import { Notices, type Notice, type Priority } from "./notices.ts";
import { persona, turnContext, type DeviceInfo, type Where } from "./persona.ts";
import { isColor, nextRate, personal, RATE_MAX, RATE_MIN, setPersonal, type Personal } from "./personal.ts";
import type { Store } from "./store.ts";
import type { Transcriber } from "./stt.ts";
import { localNow, runTool, toolDefs, type AnnounceResult, type DeviceLink, type DeviceSummary, type HomeAnswer, type PersonalRequest, type PersonalResult, type Snap, type ToolResult } from "./tools.ts";
import { QWEN_SPEAKERS } from "./qwenmodels.ts";
import { ENGINES, OUT_RATE, type Engine, type Synthesizer } from "./tts.ts";
import { Endpointer, RATE, vadGain, type Detector, type OnVadEvent, type VadEvent } from "./vad.ts";
import { SpeechPacer } from "./pacer.ts";
import { commandStart, detectionAt, preRollOf, wakeAudio, type PreRoll } from "./preroll.ts";
import { verifyWake } from "./verify.ts";
import { screenCaps, type ScreenCaps } from "./screens.ts";
import { askHomeAssistant, homeAssistantSet } from "./homeassistant.ts";

const MIC_GAP_MS = 400;                 // mic frames closer together than this belong to the same (finished) turn
const SNAP_TIMEOUT_MS = 10_000;         // the device has this long to answer a picture request
const HOME_TIMEOUT_MS = 12_000;         // the device has this long to answer a home request (its HTTP timeout is 8 s)
const ALIVE_TIMEOUT_MS = 2500;          // an open connection must answer a ping within this to keep its place
export const BUSY_CLOSE = 4409;         // close code for a refused second connection (firmware relay_client.cpp backs off)
const PLAYED_MARGIN_MS = 400;           // after the last audio is due at the device, before its mic may open again
// Speech pacing (pacer.ts): 2 KB frames, at most 1.2 s ahead of real time, released every 40 ms.
const PACING = { frameBytes: 2048, leadMs: 1200, bytesPerMs: OUT_RATE * 2 / 1000, tickMs: 40 };

type Lang = "de" | "en";
type Phrases = {
  cantDo: string; noAnswer: string; brainDown: string; notHeard: string; tooSlow: string;
  noted: string; noteFailed: string; meetingOn: string; meetingAlready: string; meetingNone: string; meetingSaved: string;
  meetingNoSummary: string; meetingEmpty: string; summarizing: string; meetingTitle: string; meetingCard: string;
  renamed(n: string): string; badName: string; slower: string; faster: string; normalRate: string; voiceSet: string;
  voiceUnknown: string; voiceLanguage: string; colorSet: string; approveAsk(t: string): string; approveTouch(t: string): string;
  newConversation: string; newConversationFixed: string; engineMissing(name: string): string; rateFixed: string;
  botReady(wake: string): string; tooManyBots(max: number, left: string): string;
};
// How the engines are called when the device speaks about them.
export const ENGINE_NAMES: Record<Engine, string> = { qwen: "Qwen", macos: "macOS", elevenlabs: "ElevenLabs", fishaudio: "Fish Audio" };
export const PHRASES: Record<Lang, Phrases> = {
  de: { cantDo: "Das kann ich von hier aus nicht machen.", noAnswer: "Darauf habe ich gerade keine Antwort.",
        brainDown: "Entschuldige, ich erreiche gerade mein Gehirn nicht.", notHeard: "Entschuldige, das habe ich nicht verstanden.",
        tooSlow: "Das dauert gerade zu lange. Versuch es bitte gleich noch einmal.",
        noted: "Notiert.", noteFailed: "Das konnte ich nicht speichern.",
        meetingOn: "Ich nehme die Besprechung auf. Sag „Meeting beenden“, wenn ihr fertig seid.",
        meetingAlready: "Die Besprechung wird schon aufgenommen.", meetingNone: "Gerade läuft keine Aufnahme.",
        meetingSaved: "Die Besprechung ist gespeichert, mit Zusammenfassung und Aufgaben.",
        meetingNoSummary: "Das Protokoll ist gespeichert, aber die Zusammenfassung hat nicht geklappt.",
        meetingEmpty: "In der Aufnahme habe ich nichts verstanden.", summarizing: "Fasse zusammen …",
        meetingTitle: "Besprechung", meetingCard: "Protokoll und Zusammenfassung sind gespeichert.",
        renamed: n => `Okay, ab jetzt heiße ich ${n}.`, badName: "Diesen Namen kann ich nicht annehmen.",
        slower: "Okay, ich spreche jetzt langsamer.", faster: "Okay, ich spreche jetzt schneller.", normalRate: "Okay, ich spreche wieder normal.",
        voiceSet: "Hallo, so klingt meine neue Stimme.", voiceUnknown: "Diese Stimme ist auf dem Mac nicht installiert.",
        voiceLanguage: "Ich kann nur deutsche und englische Stimmen nehmen.", colorSet: "Erledigt.",
        approveAsk: t => `Ich brauche deine Erlaubnis: ${t}. Ja oder nein?`,
        approveTouch: t => `Ich brauche deine Erlaubnis: ${t}. Bitte bestätige auf dem Bildschirm.`,
        newConversation: "Okay, wir fangen neu an.", newConversationFixed: "Dieses Gespräch ist fest eingestellt, ein neues kann ich nicht anfangen.",
        engineMissing: n => `Die ${n}-Stimme ist auf diesem Mac nicht eingerichtet.`, rateFixed: "Diese Stimme spricht in ihrem eigenen Tempo, das kann ich nicht ändern.",
        botReady: w => `${w} ist bereit. Sag „${w}“ zum Starten.`,
        tooManyBots: (max, left) => `Dieses Gerät hält höchstens ${max} Wake-Words. Nicht geladen: ${left}. In config.json begrenzt devices[].bots, welche Bots ein Gerät bekommt.` },
  en: { cantDo: "I can't do that from here.", noAnswer: "I don't have an answer for that right now.",
        brainDown: "Sorry, I can't reach my brain right now.", notHeard: "Sorry, I didn't catch that.",
        tooSlow: "That is taking too long. Please try again in a moment.",
        noted: "Noted.", noteFailed: "I couldn't save that.",
        meetingOn: "I'm recording the meeting. Say “stop the meeting” when you're done.",
        meetingAlready: "I'm already recording the meeting.", meetingNone: "Nothing is being recorded right now.",
        meetingSaved: "The meeting is saved, with a summary and action items.",
        meetingNoSummary: "The transcript is saved, but the summary didn't work.",
        meetingEmpty: "I didn't catch anything in the recording.", summarizing: "Summarising …",
        meetingTitle: "Meeting", meetingCard: "Transcript and summary are saved.",
        renamed: n => `Okay, from now on I'm ${n}.`, badName: "I can't take that name.",
        slower: "Okay, I'll speak more slowly.", faster: "Okay, I'll speak faster.", normalRate: "Okay, back to my normal speed.",
        voiceSet: "Hi, this is my new voice.", voiceUnknown: "That voice isn't installed on the Mac.",
        voiceLanguage: "I can only use German and English voices.", colorSet: "Done.",
        approveAsk: t => `I need your permission: ${t}. Yes or no?`,
        approveTouch: t => `I need your permission: ${t}. Please confirm on the screen.`,
        newConversation: "Okay, let's start fresh.", newConversationFixed: "This conversation is fixed in the settings, so I can't start a new one.",
        engineMissing: n => `The ${n} voice isn't set up on this Mac.`, rateFixed: "This voice speaks at its own pace; I can't change that.",
        botReady: w => `${w} is ready. Say "${w}" to start.`,
        tooManyBots: (max, left) => `This device holds at most ${max} wake words. Not loaded: ${left}. devices[].bots in config.json limits which bots a device gets.` },
};

// The alarm list the device reports: entries with a time HH:MM (00:00 to 23:59) and an optional label, cut to 60
// characters; anything else is dropped (and counted, never logged).
const ALARM_TIME = /^(?:[01]\d|2[0-3]):[0-5]\d$/;
export function validAlarms(list: unknown[]): { alarms: { time: string; label?: string }[]; dropped: number } {
  const alarms: { time: string; label?: string }[] = [];
  let dropped = 0;
  for (const x of list.slice(0, 20)) {
    const a = x as { time?: unknown; label?: unknown };
    if (typeof x !== "object" || x === null || typeof a.time !== "string" || !ALARM_TIME.test(a.time) || (a.label !== undefined && typeof a.label !== "string")) { dropped++; continue; }
    alarms.push(typeof a.label === "string" && a.label ? { time: a.time, label: [...a.label].slice(0, 60).join("") } : { time: a.time });
  }
  return { alarms, dropped: dropped + Math.max(0, list.length - 20) };
}

export type Timings = { kind: Turn["kind"]; speech_ms?: number; stt_ms?: number; first_text_ms?: number; first_audio_ms?: number;
                        text_to_audio_ms?: number; total_ms: number; result: string };
export type Voice = { name: string; locale: string };
// What the household (household.ts) offers a device: the other devices, and messages to them.
export type Household = {
  devices(self: string): DeviceSummary[];
  announce(from: string, target: string, text: string): AnnounceResult;
  // Extra screens (screens.ts): this device said hello, a button was pressed on it (the question, or null), a tool call.
  screenHello?(self: string): void;
  screenAsk?(self: string, screen: string, button: number): string | null;
  screenTool?(self: string, name: string, args: Record<string, unknown>): string;
};
export type Deps = {
  cfg: Config; store: Store; firmware: Firmware; stt: Transcriber; brain: Brain; tts: Synthesizer;
  log(ev: object): void;
  // This device in the household: its id (on every log line), name and room. Absent in tests of one session.
  id?: string; name?: string; room?: string;
  household?: Household;                 // the other devices (list_devices, announce); absent: a household of one
  arbiter?: WakeArbiter;                 // duplicate wakes across devices (arbiter.ts)
  notes?: Notes;                         // the household's notebook (shared by every device)
  sharedConversation?: boolean;          // a conversation group: the persona names no device (each turn's context does)
  wake?: WakeHooks;                      // the bots' wake-word models on this device (household.ts); absent: the default bot only
  voices?(): Voice[];                    // installed macOS voices (tts.ts installedVoices); tests pass a list
  engines?(): Engine[];                  // the voice engines set up on this Mac (tts.ts AutoTts.available); absent: all
  rateWorks?(engine: Engine): boolean;   // whether the engine follows the speaking rate (Qwen 0.6B does not); absent: yes
  endpointer?(onEvent: OnVadEvent): Detector;   // end-of-speech detector per turn (turnmodels.ts); absent: the energy one
  fetch?: typeof fetch;                 // Home Assistant's HTTP (homeassistant.ts); tests pass a fake
  // Test and smoke-test hooks only; production leaves them out, and nothing here is logged.
  debug?: { transcript?(t: string, dev: string): void; answer?(t: string, dev: string): void; timings?(t: Timings, dev: string): void };
};

// What the device says about its wake-word models: in hello ("ww":{"slots":n,"loaded":[ids]}) and after each change
// ({"t":"ww","loaded":[ids],"failed":[{"id","err"}]}).
export type WakeReport = { slots?: number; loaded: string[]; failed: { id: string; err: string }[] };
export type WakeHooks = {
  report(r: WakeReport): void;
  // The bot a wake event names, if it may be woken here: its name for the persona ("" keeps the device's own) and the
  // phrase its wake-word model listens for (for the check in verify.ts).
  bot(agent: string): { agent: string; wake: string; phrase?: string } | null;
};
export function wakeReport(v: unknown): WakeReport | null {
  if (typeof v !== "object" || v === null) return null;
  const r = v as { slots?: unknown; loaded?: unknown; failed?: unknown };
  const ids = (a: unknown) => Array.isArray(a) ? a.filter((x): x is string => typeof x === "string" && /^[0-9a-f]{16}$/.test(x)).slice(0, 32) : [];
  const failed = Array.isArray(r.failed) ? r.failed.slice(0, 32).flatMap(f => {
    const x = f as { id?: unknown; err?: unknown };
    return typeof x?.id === "string" ? [{ id: x.id.slice(0, 16), err: String(x.err ?? "failed").slice(0, 40) }] : [];
  }) : [];
  return { ...(Number.isInteger(r.slots) ? { slots: r.slots as number } : {}), loaded: ids(r.loaded), failed };
}
const WAKE_BOT_MS = 3000;               // a wake event names the bot of the mic stream that starts within this
// 2: a cancel that carries "seq" is answered with {"cancelled":seq}; 3: a wake event may announce a pre-roll; 4: button
// presses on extra screens; 5: the relay pairs devices and proves who it is (pairing.ts; see the top of this file).
// Sent after every hello.
export const PROTOCOL = 6;
// The sequence number of a device's cancel: a positive integer, or null for firmware that sends none.
export function cancelSeq(v: unknown): number | null {
  return typeof v === "number" && Number.isSafeInteger(v) && v > 0 ? v : null;
}

type Turn = {
  bot?: string; botName?: string;       // the bot that was woken (bots.ts) and its wake word; absent: the default bot
  kind: "voice" | "inject" | "announce" | "meeting" | "button";
  abort: AbortController;
  phase: "capture" | "answer";
  vad: Detector | null;
  audio: Uint8Array[]; bytes: number;
  t0: number; tEnd: number;             // turn start; end of speech (or start of an inject turn)
  guard: ReturnType<typeof setTimeout> | null;
  pauseTimeout?(): void; resumeTimeout?(): void;   // the agent's turn timeout stops while the owner is asked
  claim?: Claim;                        // this turn's place in the duplicate-wake check (arbiter.ts)
  pre?: { p: PreRoll; parts: Uint8Array[]; got: number };   // the device's pre-roll, still arriving
  wakeAt?: number;                      // when the wake event came (a wake-word turn)
  phrase?: string;                      // the wake phrase the device's model listens for
  clarity?: number | null;              // how clearly the wake word was heard (arbiter.ts), from the pre-roll
  verdict?: Promise<boolean>;           // the wake-word check (verify.ts): false when the name was not said
};
type Approval = {
  id: number; t: Turn; listening: boolean; busy: boolean; vad: Detector | null; audio: Uint8Array[]; bytes: number;
  done(ok: boolean, how: string): void;
};

export class DeviceSession implements DeviceLink {
  private ws: WebSocket | null = null;
  private lastWakeManifest = "";
  private wsToken = "";                  // the device token the open connection presented
  private turn: Turn | null = null;
  private dropMic = false;               // ignore the rest of a finished turn's mic stream until a gap
  private lastMicAt = 0;
  private pacer = new SpeechPacer(PACING, frame => this.send(frame), () => this.speechDrained());
  private idleWhenDrained = false;       // the reply is complete: go idle once the pacer has sent the last frame
  private snapWait: { id: number; done: (r: Snap) => void } | null = null;
  private homeWait = new Map<number, (r: HomeAnswer) => void>();
  private approval: Approval | null = null;
  // The last {"t":"wake"} not yet used by a turn: the bot it named and the pre-roll it announced.
  private woken: { bot?: string; wake?: string; phrase?: string; pre: PreRoll | null; at: number } | null = null;
  private approvalSeq = 0;
  private notes_: Notes;
  private noticeQ: Notices;
  private announceQ: Notice[] = [];
  private meeting: MeetingRecorder | null = null;
  private meetingLang: Lang = "de";
  private meetingTimer: ReturnType<typeof setTimeout> | null = null;
  private meetingStarting: { cancelled: string } | null = null;   // "Meeting starten" said, the announcement still playing
  private toolsOff = false;              // the meeting summary turn: the device tools refuse every call
  // What the device can show of the relay's extra screens (its hello's "screens"): undefined before the first hello,
  // null for firmware without them.
  screenCaps: ScreenCaps | null | undefined = undefined;
  snapTimeoutMs = SNAP_TIMEOUT_MS;
  aliveTimeoutMs = ALIVE_TIMEOUT_MS;
  homeTimeoutMs = HOME_TIMEOUT_MS;
  private d: Deps;
  private log: (ev: object) => void;     // every line names the device
  readonly id: string;
  constructor(d: Deps) {
    this.d = d;
    this.id = d.id ?? "device";
    this.log = d.id ? ev => d.log({ dev: d.id, ...ev }) : ev => d.log(ev);
    this.notes_ = d.notes ?? new Notes(d.cfg.notes.dir, d.cfg.timezone);
    this.noticeQ = new Notices(d.cfg.notifications.keep);
  }
  get notes() { return this.notes_; }

  // ---------- connection ----------
  // token: the device token this connection presented (server.ts checked it).
  attach(ws: WebSocket, token = "") {
    const cur = this.ws;
    if (!cur || cur.readyState !== 1) { this.adopt(ws, token, []); return; }
    // An open connection holds the place: hold the newcomer (keeping what it sends) until we know whether that one lives.
    const held: [Parameters<typeof this.onFrame>[0], boolean][] = [];
    const hold = (data: Parameters<typeof this.onFrame>[0], isBinary: boolean) => { held.push([data, isBinary]); };
    ws.on("message", hold);
    void (async () => {
      for (;;) {
        const old = this.ws;
        const alive = !!old && old.readyState === 1 && await this.alive(old);
        if (this.ws !== old) continue;                     // replaced meanwhile: ask about the new one
        ws.off("message", hold);
        if (ws.readyState !== 1) return;                   // the newcomer left
        if (!alive) { this.adopt(ws, token, held); return; }
        const same = !!token && safeEqual(token, this.wsToken), reason = same ? "token_in_use" : "other_device";
        this.log({ ev: "device_refused", why: reason });
        try { ws.send(JSON.stringify({ busy: { reason, retry: 30 } })); } catch { /* gone */ }
        try { ws.close(BUSY_CLOSE, same ? "token already connected" : "another device is connected"); } catch { /* gone */ }
        return;
      }
    })();
  }
  // Whether an open connection answers a ping in time.
  private alive(ws: WebSocket): Promise<boolean> {
    return new Promise(res => {
      const done = (ok: boolean) => { clearTimeout(timer); ws.off("pong", onPong); ws.off("close", onGone); res(ok); };
      const onPong = () => done(true), onGone = () => done(false);
      const timer = setTimeout(() => done(false), this.aliveTimeoutMs);
      ws.on("pong", onPong); ws.on("close", onGone);
      try { ws.ping(); } catch { done(false); }
    });
  }
  private adopt(ws: WebSocket, token: string, held: [Parameters<typeof this.onFrame>[0], boolean][]) {
    if (this.ws) { const old = this.ws; try { old.close(1000, "replaced"); } catch { /* gone */ } this.detached(old); }
    this.ws = ws; this.wsToken = token;
    this.lastWakeManifest = "";
    ws.on("message", (data, isBinary) => { if (this.ws === ws) this.onFrame(data, isBinary); });
    ws.on("close", () => this.detached(ws));
    ws.on("error", () => this.detached(ws));
    this.log({ ev: "device_connected" });
    for (const [data, isBinary] of held) this.onFrame(data, isBinary);
  }
  private onFrame(data: Buffer | ArrayBuffer | Buffer[], isBinary: boolean) {
    const buf = Array.isArray(data) ? Buffer.concat(data) : Buffer.isBuffer(data) ? data : Buffer.from(data as ArrayBuffer);
    this.onMessage(isBinary ? new Uint8Array(buf.buffer, buf.byteOffset, buf.byteLength) : buf.toString("utf8")).catch(e => this.log({ ev: "message_error", err: (e as Error).message }));
  }
  private detached(ws: WebSocket) {
    if (this.ws !== ws) return;
    this.ws = null; this.wsToken = "";
    this.controls.disconnect();
    this.stopTurn("device_closed");
    this.log({ ev: "device_closed" });
  }
  online(): boolean { return this.ws?.readyState === 1; }
  send(msg: object | Uint8Array) {
    if (!this.online()) return;
    try { this.ws!.send(msg instanceof Uint8Array ? msg : JSON.stringify(msg), { binary: msg instanceof Uint8Array }); } catch { /* closing */ }
  }
  private state(s: "listening" | "thinking" | "speaking" | "idle") { this.send({ state: s }); }

  // ---------- DeviceLink (the tools' view) ----------
  info(): DeviceInfo { const x = this.d.store.data.device; return { camera: x.cam === true, home: x.home === true || homeAssistantSet(this.d.cfg.homeAssistant), matter: x.matter === true, switches: this.matterSwitches().length > 0, touch: x.touch === true, board: x.board ?? DEFAULT_BOARD, household: this.household() }; }
  // Where this device is, for the agent: its name and room. Only in a household of several devices or with a room set.
  where(): Where | undefined {
    if (!this.d.name || (!this.d.room && !this.d.household)) return undefined;
    return { name: this.d.name, room: this.d.room ?? "" };
  }
  private household(): boolean { return !!this.d.household && this.d.household.devices(this.id).length > 1; }
  devices(): DeviceSummary[] { return this.d.household?.devices(this.id) ?? []; }
  announce(target: string, text: string): AnnounceResult {
    return this.d.household ? this.d.household.announce(this.id, target, text) : { sent: [], offline: [], unknown: true };
  }
  screenTool(name: string, args: Record<string, unknown>): string {
    return this.d.household?.screenTool?.(this.id, name, args) ?? "Extra screens are not available here.";
  }
  noteBy() { return this.d.name ? { device: this.d.name, room: this.d.room } : undefined; }
  inTurn(): boolean { return this.turn !== null; }
  alarms() { return this.d.store.data.alarms; }
  timerEnds() { return this.d.store.data.timerEnds; }
  private controls = new DeviceControls();
  matterSwitches() { return this.controls.matterSwitches(); }
  control(cmd: Control) { return this.controls.request(cmd, msg => this.send(msg)); }
  tools() { return this.toolsOff ? [] : toolDefs(this.info()); }
  callTool(name: string, args: Record<string, unknown>): Promise<ToolResult> {
    if (this.toolsOff) { this.log({ ev: "tool_refused", why: "no_tools" }); return Promise.resolve({ text: "No tools are available in this turn. Answer from the text you were given." }); }
    return runTool(name, args, this, this.d.cfg, this.log);
  }
  me(): Personal { return personal(this.d.cfg, this.d.store); }

  requestSnap(): Promise<Snap> {
    if (this.snapWait) return Promise.resolve({ err: "busy" });
    if (!this.online()) return Promise.resolve({ err: "offline" });
    const id = (Math.floor(Math.random() * 0x7fffffff) >>> 0) + 1;   // 1..2^31; stale frames carry other ids
    return new Promise<Snap>(resolve => {
      const timer = setTimeout(() => done({ err: "timeout" }), this.snapTimeoutMs);
      const done = (r: Snap) => { clearTimeout(timer); if (this.snapWait?.id === id) this.snapWait = null; resolve(r); };
      this.snapWait = { id, done };
      this.send({ snap: { id } });
    });
  }
  // Home Assistant: the relay asks it itself when config.json has homeAssistant (homeassistant.ts), else the device does.
  requestHome(text: string, lang: string): Promise<HomeAnswer> {
    if (homeAssistantSet(this.d.cfg.homeAssistant)) return askHomeAssistant(this.d.cfg.homeAssistant, text, lang, this.d.fetch);
    if (!this.online()) return Promise.resolve({ err: "offline" });
    const id = (Math.floor(Math.random() * 0x7fffffff) >>> 0) + 1;
    return new Promise<HomeAnswer>(resolve => {
      const timer = setTimeout(() => done({ err: "timeout" }), this.homeTimeoutMs);
      const done = (r: HomeAnswer) => { clearTimeout(timer); this.homeWait.delete(id); resolve(r); };
      this.homeWait.set(id, done);
      this.send({ home: { id, text, lang } });
    });
  }

  // ---------- notifications ----------
  // speak: read it out once the device is free whatever notifications.speakHigh says, and only when the device is online
  // now (an announcement from another room, "das Essen ist fertig", is stale by the time a device comes back).
  notify(title: string, body: string, priority: Priority, opts: { speak?: boolean } = {}): Notice {
    const n = this.noticeQ.add(title, body, priority);
    this.log({ ev: "notify", priority, online: this.online(), ...(opts.speak ? { announce: true } : {}) });
    this.sendNotice(n, false);
    if (opts.speak ? this.online() : priority === "high" && this.d.cfg.notifications.speakHigh) { this.announceQ.push(n); this.announceNext(); }
    return n;
  }
  notices(limit: number): Notice[] {
    const list = this.noticeQ.recent(limit).map(n => ({ ...n }));
    this.noticeQ.seenAll();
    this.send({ notify_seen: { all: true } });
    return list;
  }
  private sendNotice(n: Notice, quiet: boolean) {
    this.send({ notify: { id: n.id, title: screenText(n.title, 60), body: screenText(n.body, 240), prio: n.priority, quiet,
                          unseen: this.noticeQ.unseen().length } });
  }
  // A high-priority notification is read out when the device is free: no turn, no speech playing, no meeting.
  private announceNext() {
    if (this.turn || this.pacer.busy || !this.online() || this.meeting || this.meetingStarting || !this.announceQ.length) return;
    const n = this.announceQ.shift()!;
    const text = speakable(`${n.title}. ${n.body}`), lang = detectLanguage(text, this.d.cfg.defaultLanguage);
    const t = this.newTurn("announce", "answer");
    this.speakAndEnd(t, text, lang, "announced", { kind: "announce" });
  }

  // ---------- personal settings ----------
  private look() {
    const p = this.me();
    this.send({ look: { name: screenText(p.assistantName.toUpperCase(), 16), eye: p.eyeColor.toUpperCase(), accent: p.accentColor.toUpperCase() } });
  }
  personalize(req: PersonalRequest): PersonalResult {
    const patch: Parameters<typeof setPersonal>[1] = {}, changed: string[] = [];
    if (req.name !== undefined) {
      const name = req.name.trim();
      if (!name || name.length > 16 || !/^[\p{L}\p{N}][\p{L}\p{N} '-]*$/u.test(name) || screenText(name, 16) !== name)
        return { ok: false, code: "bad_name", message: "That name can't be used: up to 16 letters, digits, spaces or hyphens." };
      patch.assistantName = name; changed.push(`name ${name}`);
    }
    for (const [k, v] of [["eyeColor", req.eyeColor], ["accentColor", req.accentColor]] as const) {
      if (v === undefined) continue;
      if (!isColor(v)) return { ok: false, code: "bad_color", message: "Colours must look like #39FF14." };
      patch[k] = v.toUpperCase(); changed.push(`${k === "eyeColor" ? "eye" : "accent"} colour ${v}`);
    }
    if (req.rate !== undefined) {
      if (!(req.rate === 0 || (req.rate >= RATE_MIN && req.rate <= RATE_MAX))) return { ok: false, code: "bad_rate", message: `The speaking rate must be 0 (normal) or ${RATE_MIN} to ${RATE_MAX} words per minute.` };
      patch.rate = Math.round(req.rate); changed.push(req.rate ? `speaking rate ${patch.rate} words per minute` : "normal speaking rate");
    }
    const engines = this.d.engines?.() ?? [...ENGINES];
    if (req.engine !== undefined) {
      if (!ENGINES.includes(req.engine)) return { ok: false, code: "unknown_engine", message: `The engine must be one of ${ENGINES.join(", ")}.` };
      if (!engines.includes(req.engine)) return { ok: false, code: "engine_unavailable", message: `The ${ENGINE_NAMES[req.engine]} voice is not set up on this Mac.` };
      patch.engine = req.engine; changed.push(`voice engine ${ENGINE_NAMES[req.engine]}`);
    }
    if (req.voice !== undefined) {
      // A Qwen speaker (the same one for both languages) or an installed macOS voice; the engine follows the choice. A
      // name that is both goes to the engine the device speaks with now.
      const want = req.voice.trim().toLowerCase(), all = this.d.voices?.() ?? [];
      const speaker = engines.includes("qwen") ? QWEN_SPEAKERS.find(x => x === want.replace(/[\s-]+/g, "_")) : undefined;
      const exact = all.find(x => x.name.toLowerCase() === want);
      if (speaker && (!exact || this.me().engine === "qwen")) {
        patch.speakers = { de: speaker, en: speaker }; patch.engine = "qwen"; changed.push(`Qwen speaker ${speaker}`);
      } else {
        const v = exact ?? all.find(x => x.name.toLowerCase().startsWith(want));
        if (!v) return { ok: false, code: "unknown_voice", message: `That voice is not installed on the Mac (System Settings, Accessibility, Spoken Content)${engines.includes("qwen") ? `; the Qwen speakers are ${QWEN_SPEAKERS.join(", ")}` : ""}.` };
        const slot = v.locale.startsWith("de") ? "de" : v.locale.startsWith("en") ? "en" : null;
        if (!slot) return { ok: false, code: "wrong_language", message: "Only German and English voices can be used." };
        patch.voices = { [slot]: v.name }; patch.engine = "macos"; changed.push(`${slot === "de" ? "German" : "English"} macOS voice ${v.name}`);
      }
    }
    if (!changed.length) return { ok: false, code: "nothing", message: "Nothing to change." };
    setPersonal(this.d.store, patch);
    this.log({ ev: "personalized", what: Object.keys(patch) });
    this.look();
    return { ok: true, code: "ok", message: `Changed: ${changed.join(", ")}.`, slot: patch.voices?.de ? "de" : patch.voices?.en ? "en" : undefined };
  }

  // ---------- messages ----------
  async onMessage(msg: string | Uint8Array) {
    if (typeof msg !== "string") return this.onBinary(msg);
    let m: Record<string, unknown>; try { m = JSON.parse(msg); } catch { return; }
    const str = (v: unknown, max: number) => (typeof v === "string" && v ? v.slice(0, max) : undefined);
    if (!m || typeof m !== "object") return;
    if (m.t === "control_result") return this.controls.receive(m);
    if (m.t === "switches") return this.controls.updateSwitches(m.list);
    if (m.t === "hello") {
      this.controls.hello(m.proto, m.switches);
      this.send({ proto: PROTOCOL });
      this.d.store.update(s => {
        s.device = { fw: installedVersion(m.fw), board: deviceBoard(m.board),   // no board: an orb (firmware 0.6)
                     cam: m.cam === true, matter: m.matter === true, home: m.home === true, touch: m.touch === true };
      });
      this.offerFirmware();
      this.lastWakeManifest = "";
      const ww = wakeReport(m.ww);
      this.d.wake?.report(ww ?? { loaded: [], failed: [] });
      this.look();
      this.screenCaps = screenCaps(m.screens);
      this.d.household?.screenHello?.(this.id);
      if (this.meeting) this.send({ meeting: { on: true, secs: Math.floor(this.meeting.elapsedMs() / 1000) } });
      for (const n of this.noticeQ.unseen().slice(-5)) this.sendNotice(n, true);   // what was missed while offline
      this.announceNext();
    }
    else if (m.t === "wake") {                                            // a wake word: its mic stream (and pre-roll) follows
      const id = typeof m.bot === "string" ? m.bot.slice(0, 64) : "";
      const bot = id ? this.d.wake?.bot(id) ?? null : null;
      if (id && !bot) this.log({ ev: "wake_unknown_bot" });
      const pre = preRollOf(m);
      if (!bot && !pre) { this.woken = null; return; }
      this.woken = { ...(bot ? { bot: bot.agent, wake: bot.wake, phrase: bot.phrase } : {}), pre, at: Date.now() };
      if (pre) this.dropMic = false;                                    // what follows is this wake's stream, not a finished turn's
    }
    else if (m.t === "ww") { const r = wakeReport(m); if (r) this.d.wake?.report(r); }
    else if (m.t === "timer") {
      const left = m.left;
      if (typeof left === "number" && Number.isInteger(left) && left >= 0 && left <= 86400)
        this.d.store.update(s => { s.timerEnds = left ? Date.now() + left * 1000 : 0; });
    }
    else if (m.t === "alarms" && Array.isArray(m.list)) {
      const { alarms, dropped } = validAlarms(m.list);
      if (dropped) this.log({ ev: "alarms_dropped", count: dropped });
      this.d.store.update(s => { s.alarms = alarms; });
    }
    else if (m.t === "cancel") {                                           // tap or wake word: stop now (the device stopped its mic first)
      if (this.meetingStarting) this.meetingStarting.cancelled ||= "tap";
      const seq = cancelSeq(m.seq), running = !!this.turn || this.pacer.busy;
      if (running) this.stopTurn("cancelled");
      // The answer goes out after everything of the stopped turn (stopTurn is synchronous) and before anything of a turn
      // the device opens next (its mic frames come after the cancel).
      if (seq !== null) this.send({ cancelled: seq });
      else if (running) this.state("idle");
      this.dropMic = false;
    }
    else if (m.t === "approve") { if (this.approval && this.approval.id === Number(m.id)) this.approval.done(m.allow === true, "touch"); }
    else if (m.t === "notify_seen") this.noticeQ.seen(Number(m.id));
    else if (m.t === "meeting_stop") void this.stopMeeting("touch");
    else if (m.t === "screen_button") this.button(str(m.id, 32) ?? "", Number(m.b));
    else if (m.t === "home") this.homeWait.get(Number(m.id))?.({ ok: m.ok === true, type: str(m.type, 20), speech: str(m.speech, 400), code: str(m.code, 40), err: str(m.err, 40) });
    else if (m.t === "snap_error") { if (this.snapWait && this.snapWait.id === Number(m.id)) this.snapWait.done({ err: String(m.err || "failed").slice(0, 40) }); }
    else if (m.t === "greet" && !this.turn && !this.meeting && !this.meetingStarting) {
      const owner = this.d.cfg.ownerName || "The owner";
      const label = typeof m.label === "string" && m.label ? ` (the alarm was labelled "${m.label.slice(0, 60)}")` : "";
      this.inject(`${owner}'s alarm just went off and they turned it off${label}. Say a short, warm good morning with the time, and offer the weather in one sentence. Then stop.`);
    }
  }

  private async onBinary(b: Uint8Array) {
    const snap = snapFrame(b);
    if (snap) {                                                           // a picture: never mic audio, never kept
      if (this.snapWait?.id === snap.id) this.snapWait.done({ jpeg: new Uint8Array(snap.jpeg) });
      else this.log({ ev: "snap_unexpected", bytes: snap.jpeg.byteLength });
      return;
    }
    const now = Date.now(), gap = now - this.lastMicAt; this.lastMicAt = now;
    if (this.approval?.listening) { this.dropMic = false; this.approvalAudio(this.approval, b); return; }   // a spoken yes or no
    if (this.meeting && !this.turn) { this.meeting.push(b); return; }   // meeting mode: everything goes to the recorder
    // A turn the relay ended leaves mic frames in flight until the device hears "thinking"/"idle"; a new wake starts
    // after a gap in the stream.
    if (this.dropMic) { if (gap < MIC_GAP_MS) return; this.dropMic = false; }
    if (this.turn?.phase === "answer" || (!this.turn && this.pacer.busy)) this.stopTurn("barge_in");   // new wake while answering
    if (!this.turn) this.startCapture();
    const t = this.turn!;
    if (t.phase !== "capture" || !t.vad) return;
    if (t.pre) { b = this.takePreRoll(t, b); if (!b.byteLength || this.turn !== t || t.phase !== "capture") return; }
    this.capture(t, b);
  }
  private capture(t: Turn, b: Uint8Array) {
    if (t.bytes < (this.d.cfg.vad.maxTurnSeconds + 1) * RATE * 2) { t.audio.push(b); t.bytes += b.byteLength; }
    t.vad!.push(b);                                                      // events come to onVad (now or a few ms later)
  }
  // Collects the pre-roll; once it is complete, starts the command where the name ended and returns what follows it.
  private takePreRoll(t: Turn, b: Uint8Array): Uint8Array {
    const pre = t.pre!, take = Math.min(b.byteLength, pre.p.bytes - pre.got);
    pre.parts.push(b.subarray(0, take)); pre.got += take;
    if (pre.got < pre.p.bytes) return b.subarray(b.byteLength);
    t.pre = undefined;
    const pcm = Buffer.concat(pre.parts), det = detectionAt(pcm.length, pre.p), cut = commandStart(pcm.length, pre.p);
    const heard = pcm.subarray(0, det), wake = wakeAudio(pcm, cut);
    t.clarity = clarity(heard);
    t.vad!.warm?.(wake, vadGain(wake));
    this.log({ ev: "preroll", ms: Math.round(pcm.length / 32), cut_ms: Math.round((det - cut) / 32), rise: pre.p.riseMs !== null,
               clarity: t.clarity === null ? null : Math.round(t.clarity * 10) / 10 });
    const vc = this.d.cfg.wakeVerify;
    if (vc.enabled && t.phrase) {
      t.verdict = verifyWake(this.d.stt, heard, t.phrase, vc.timeoutMs).then(v => {
        this.log({ ev: "wake_verify", ok: v.ok, why: v.why, ms: v.ms });
        if (!v.ok && this.turn === t) { this.stopTurn("not_wake"); this.dropMic = t.phase === "capture"; this.state("idle"); }
        return v.ok;
      });
    }
    if (cut < pcm.length) this.capture(t, pcm.subarray(cut));
    return b.subarray(take);
  }
  private detector(onEvent: OnVadEvent): Detector { return this.d.endpointer?.(onEvent) ?? new Endpointer(this.d.cfg.vad, onEvent); }
  private onVad(t: Turn, ev: Exclude<VadEvent, null>) {
    if (this.turn !== t || t.phase !== "capture") return;
    if (ev === "speech_start") {
      this.state("listening");
      if (this.d.arbiter?.enabled && t.kind === "voice") t.claim = this.d.arbiter.begin(this.id, t.wakeAt ?? Date.now(), t.clarity ?? null, t.bot ?? "");
      return;
    }
    const v = t.vad!;
    this.log({ ev: "end_of_speech", engine: v.engine, by: v.by, ...("pauseAtEnd" in v ? { pause_ms: v.pauseAtEnd } : {}) });
    this.endCapture(t, ev);
  }

  // ---------- turns ----------
  private newTurn(kind: Turn["kind"], phase: Turn["phase"]): Turn {
    const t: Turn = { kind, abort: new AbortController(), phase, vad: null, audio: [], bytes: 0, t0: Date.now(), tEnd: Date.now(), guard: null };
    this.turn = t;
    return t;
  }
  private startCapture() {
    if (this.meetingStarting) this.meetingStarting.cancelled ||= "wake";
    const t = this.newTurn("voice", "capture");
    const w = this.woken && Date.now() - this.woken.at < WAKE_BOT_MS ? this.woken : null;
    this.woken = null;
    if (w?.bot) { t.bot = w.bot; t.botName = w.wake || undefined; t.phrase = w.phrase || undefined; }
    if (w) t.wakeAt = w.at;
    if (w?.pre) t.pre = { p: w.pre, parts: [], got: 0 };
    t.vad = this.detector(ev => this.onVad(t, ev));
    // Wall-clock guard in case the mic stream stops without an end (the endpointer counts audio, not time).
    t.guard = setTimeout(() => { if (this.turn === t && t.phase === "capture") this.endCapture(t, t.vad!.speaking ? "max_length" : "no_speech"); },
                         (this.d.cfg.vad.maxTurnSeconds + 2) * 1000);
  }
  private endCapture(t: Turn, why: string) {
    if (t.guard) { clearTimeout(t.guard); t.guard = null; }
    this.dropMic = true;                                                 // the rest of this stream belongs to this turn
    if (why === "no_speech") { this.finish(t, "no_speech"); this.state("idle"); return; }
    t.phase = "answer"; t.tEnd = Date.now();
    if (t.claim) this.d.arbiter!.ended(t.claim, t.tEnd);
    this.state("thinking");                                              // the device stops its mic here
    const pcm = Buffer.concat(t.audio); t.audio = [];
    this.answer(t, { pcm }).catch(e => this.log({ ev: "turn_error", err: (e as Error).message }));
  }
  // A button on an extra screen: its fixed question goes to the agent as a turn from this device, never anything else
  // (no voice command, no action of the relay's own). Ignored while the device is busy.
  private button(screen: string, b: number) {
    const ask = this.d.household?.screenAsk?.(this.id, screen, b) ?? null;
    if (!ask) { this.log({ ev: "screen_button", result: "unknown" }); return; }
    if (this.turn || this.meeting || this.meetingStarting || this.approval) { this.log({ ev: "screen_button", result: "busy" }); return; }
    this.log({ ev: "screen_button", result: "asked" });
    if (this.pacer.busy) this.dropAudio();
    const t = this.newTurn("button", "answer");
    this.state("thinking");
    this.answer(t, { text: ask }).catch(e => this.log({ ev: "turn_error", err: (e as Error).message }));
  }
  private inject(text: string) {
    if (this.pacer.busy) this.dropAudio();
    const t = this.newTurn("inject", "answer");
    this.state("thinking");
    this.answer(t, { text }).catch(e => this.log({ ev: "turn_error", err: (e as Error).message }));
  }

  // Ends the current turn: stops the agent, speech and pending device requests.
  private stopTurn(reason: string) {
    const t = this.turn;
    if (t) { t.abort.abort(new Error(reason)); if (t.guard) clearTimeout(t.guard); this.finish(t, reason); }
    this.snapWait?.done({ err: "cancelled" });
    for (const done of [...this.homeWait.values()]) done({ err: "cancelled" });
    this.approval?.done(false, "cancelled");
    this.dropAudio(); this.idleWhenDrained = false;
  }
  private finish(t: Turn, result: string) {
    if (this.turn !== t) return;
    this.turn = null;
    if (t.claim) this.d.arbiter!.gone(t.claim);
    const timings: Timings = { kind: t.kind, total_ms: Date.now() - t.t0, result };
    this.log({ ev: "turn", ...timings });
    setTimeout(() => this.announceNext(), 0);
  }

  private async answer(t: Turn, input: { pcm?: Uint8Array; text?: string }) {
    const { cfg } = this.d, log = this.log, sig = t.abort.signal, timings: Partial<Timings> = { kind: t.kind };
    let lang: Lang = cfg.defaultLanguage, text = input.text ?? "";
    if (t.kind === "button") lang = detectLanguage(text, cfg.defaultLanguage);
    if (input.pcm) {
      timings.speech_ms = Math.round(input.pcm.byteLength / (RATE * 2 / 1000));
      if (t.verdict && !(await t.verdict)) return;                        // not the wake word: the check stopped the turn
      if (sig.aborted) return;
      const t1 = Date.now();
      try { text = await this.d.stt.transcribe(wav(input.pcm, RATE), AbortSignal.any([sig, AbortSignal.timeout(cfg.stt.timeoutSeconds * 1000)])); }
      catch (e) {
        if (sig.aborted) return;
        log({ ev: "stt_failed", err: (e as Error).name });
        return this.speakAndEnd(t, PHRASES[lang].notHeard, lang, "stt_failed", timings);
      }
      timings.stt_ms = Date.now() - t1;
      if (sig.aborted) return;
      if (!text) { log({ ev: "stt_empty", ...timings }); this.finish(t, "empty"); this.state("idle"); return; }
      // Another device heard the same question louder: it answers, this one goes back to idle without a word.
      if (t.claim && !(await this.d.arbiter!.claim(t.claim, text, levelDb(input.pcm)))) {
        if (sig.aborted || this.turn !== t) return;
        this.finish(t, "duplicate"); this.state("idle"); return;
      }
      if (sig.aborted) return;
      lang = detectLanguage(text, cfg.defaultLanguage);
      this.d.debug?.transcript?.(text, this.id);
      const cmd = parseCommand(text, this.me().assistantName);              // the relay's own voice commands
      if (cmd) return this.command(t, cmd, lang, timings);
    }

    // Speech out: each finished sentence starts rendering at once (the next one renders while this one plays). Its
    // audio streams to the device as it is made once the sentences before it have been queued; until then its pieces
    // wait here, so the sentences play in order.
    let said = "", buf = "", spoken = false, denied = false, statusShown = false, firstTextAt = 0, chain: Promise<void> = Promise.resolve();
    const out = (audio: Uint8Array) => {
      if (sig.aborted || this.turn !== t || !audio.byteLength) return;
      if (!spoken) {
        spoken = true; this.state("speaking");
        if (timings.first_audio_ms === undefined) {
          timings.first_audio_ms = Date.now() - t.tEnd;
          if (firstTextAt) timings.text_to_audio_ms = Date.now() - firstTextAt;
        }
      }
      this.queueAudio(audio);
    };
    const speak = (sentence: string) => {
      const s = speakable(sentence);
      if (!s) return;
      said += (said ? " " : "") + s;
      let live = false, streamed = false;
      const early: Uint8Array[] = [];
      const pcm = this.d.tts.synth(s, detectLanguage(said, lang), sig, c => { streamed = true; if (live) out(c); else early.push(c); });
      pcm.catch(() => {});
      chain = chain.then(async () => {
        if (sig.aborted) return;
        live = true;
        for (const c of early.splice(0)) out(c);
        const audio = await pcm;
        if (!streamed) out(audio);                          // a voice that does not stream
      }).catch(e => { if (!sig.aborted) log({ ev: "tts_failed", err: (e as Error).message.slice(0, 120) }); });
    };
    // The agent's turn timeout, paused while the owner is asked for a permission.
    const timeout = new AbortController();
    let left = cfg.agent.turnTimeoutSeconds * 1000, since = Date.now(), timer: ReturnType<typeof setTimeout> | null = null;
    const fire = () => timeout.abort(new DOMException("The agent took too long", "TimeoutError"));
    const arm = () => { since = Date.now(); timer = setTimeout(fire, Math.max(0, left)); };
    t.pauseTimeout = () => { if (timer) { clearTimeout(timer); timer = null; left -= Date.now() - since; } };
    t.resumeTimeout = () => { if (!timer && !timeout.signal.aborted) arm(); };
    arm();
    const t2 = Date.now();
    let result = "answered";
    try {
      await this.d.brain.turn(
        { text, persona: persona(t.botName ? { ...this.who(), assistant: t.botName } : this.who(), this.info()), context: turnContext(localNow(cfg.timezone), cfg.agent.session === "persistent", this.where()),
          ...(t.bot ? { bot: t.bot } : {}) },
        { onText: chunk => {
            if (timings.first_text_ms === undefined) { timings.first_text_ms = Date.now() - t2; firstTextAt = Date.now(); }
            buf += chunk; const r = takeSentences(buf, false); buf = r.rest; r.done.forEach(speak);
          },
          onDenied: () => { denied = true; },
          onStatus: activity => {
            if (this.turn !== t) return;
            statusShown = true;
            this.send({ status: screenText(activityText(activity), 60) });
          },
          approve: async (req, signal) => {
            await chain;                                          // what the agent said so far is queued first
            const ok = await this.approve(t, req, lang, signal);
            spoken = false;                                       // the answer that follows says "speaking" again
            return ok;
          } },
        AbortSignal.any([sig, timeout.signal]));
      takeSentences(buf, true).done.forEach(speak); buf = "";
      if (!said) { result = denied ? "denied" : "no_text"; speak(PHRASES[lang][denied ? "cantDo" : "noAnswer"]); }
    } catch (e) {
      if (sig.aborted) return;
      const isTimeout = (e as Error).name === "TimeoutError";
      log({ ev: "agent_failed", timeout: isTimeout, err: isTimeout ? null : (e as Error).message.slice(0, 120) });
      result = isTimeout ? "agent_timeout" : "agent_failed";
      if (!said) speak(PHRASES[lang][isTimeout ? "tooSlow" : "brainDown"]);
    } finally { if (timer) clearTimeout(timer); }
    if (statusShown && this.turn === t) this.send({ status: "" });
    this.d.debug?.answer?.(said, this.id);
    await chain;
    if (sig.aborted || this.turn !== t) return;
    this.d.debug?.timings?.({ ...timings, total_ms: Date.now() - t.t0, result } as Timings, this.id);
    this.log({ ev: "timings", ...timings });
    this.finish(t, result);
    if (this.pacer.busy) this.idleWhenDrained = true; else this.state("idle");
  }
  private speakAndEnd(t: Turn, phrase: string, lang: Lang, result: string, timings: Partial<Timings>): Promise<void> {
    return this.d.tts.synth(phrase, lang, t.abort.signal).then(pcm => {
      if (this.turn !== t) return;
      this.state("speaking"); this.idleWhenDrained = true; this.queueAudio(pcm);   // a short phrase may drain at once
    }).catch(() => { if (this.turn === t) this.state("idle"); }).finally(() => { this.log({ ev: "timings", ...timings }); this.finish(t, result); });
  }
  private who() {
    const c = this.d.cfg;
    return { assistant: this.me().assistantName, owner: c.ownerName, place: c.home.place, language: c.defaultLanguage,
             where: this.d.sharedConversation ? undefined : this.where() };
  }

  // ---------- the relay's own voice commands ----------
  private async command(t: Turn, cmd: Command, lang: Lang, timings: Partial<Timings>) {
    const P = PHRASES[lang], log = this.log;
    log({ ev: "command", kind: cmd.kind });
    const say = (phrase: string, result: string) => this.speakAndEnd(t, phrase, lang, result, timings);
    if (cmd.kind === "note") {
      try { this.notes_.add(cmd.text, "voice", new Date(), this.noteBy()); return say(P.noted, "note"); }
      catch (e) { log({ ev: "note_failed", err: (e as Error).name }); return say(P.noteFailed, "note_failed"); }
    }
    if (cmd.kind === "meeting_start") {
      if (this.meeting) return say(P.meetingAlready, "meeting_already");
      // Until the announcement has played, no notification is read out (it would take the turn), and only a tap or a
      // new wake call the start off.
      const starting = this.meetingStarting = { cancelled: "" };
      try {
        await say(P.meetingOn, "meeting_start");
        await this.played();                                     // the device must not record its own announcement
      } finally { if (this.meetingStarting === starting) this.meetingStarting = null; }
      const why = starting.cancelled || (this.meeting ? "already" : !this.online() ? "offline" : this.turn ? "busy" : "");
      if (why) { log({ ev: "meeting_start_cancelled", why }); setTimeout(() => this.announceNext(), 0); return; }
      this.startMeeting(lang);
      return;
    }
    if (cmd.kind === "new_conversation") {
      const ok = await (this.d.brain.newConversation?.() ?? this.d.brain.endConversation().then(() => true)).catch(() => false);
      return say(ok ? P.newConversation : P.newConversationFixed, ok ? "new_conversation" : "new_conversation_fixed");
    }
    if (cmd.kind === "meeting_stop") return this.meeting ? (this.finish(t, "meeting_stop"), this.stopMeeting("voice")) : say(P.meetingNone, "meeting_none");
    if (cmd.kind === "rename") {
      const r = this.personalize({ name: cmd.name });
      return say(r.ok ? P.renamed(cmd.name) : P.badName, "rename");
    }
    if (cmd.kind === "rate") {
      this.personalize({ rate: nextRate(this.me().rate, cmd.change) });      // kept for the voices that follow it
      if (this.d.rateWorks && !this.d.rateWorks(this.me().engine)) return say(P.rateFixed, "rate_fixed");
      return say(cmd.change === "slower" ? P.slower : cmd.change === "faster" ? P.faster : P.normalRate, "rate");
    }
    if (cmd.kind === "engine") {
      const r = this.personalize({ engine: cmd.engine });
      if (!r.ok) return say(P.engineMissing(ENGINE_NAMES[cmd.engine]), "engine_unavailable");
      return this.speakAndEnd(t, P.voiceSet, lang, "engine", timings);       // in the new voice
    }
    if (cmd.kind === "voice") {
      const r = this.personalize({ voice: cmd.name });
      if (!r.ok) return say(r.code === "wrong_language" ? P.voiceLanguage : P.voiceUnknown, "voice_unknown");
      return this.speakAndEnd(t, PHRASES[r.slot ?? lang].voiceSet, r.slot ?? lang, "voice", timings);   // in the new voice
    }
    this.personalize(cmd.target === "eye" ? { eyeColor: cmd.hex } : { accentColor: cmd.hex });
    return say(P.colorSet, "color");
  }

  // ---------- approvals ----------
  private approve(t: Turn, req: ApprovalRequest, lang: Lang, signal: AbortSignal): Promise<boolean> {
    const a = this.d.cfg.approvals, log = this.log;
    if (!a.enabled || !this.online() || this.turn !== t || this.approval || signal.aborted) return Promise.resolve(false);
    const touch = this.info().touch === true, touchOnly = a.touchOnly.includes(req.kind), voice = a.voice && !touchOnly;
    if (!touch && !voice) { log({ ev: "approval", result: "denied", how: "no_buttons", kind: req.kind }); return Promise.resolve(false); }
    const id = ++this.approvalSeq, t0 = Date.now();
    const shown = approvalText(req, lang);
    const title = shown.screen || req.kind;
    t.pauseTimeout?.();
    return new Promise<boolean>(resolve => {
      const ap: Approval = { id, t, listening: false, busy: false, vad: null, audio: [], bytes: 0, done: () => {} };
      const onAbort = () => ap.done(false, "cancelled");
      const timer = setTimeout(() => ap.done(false, "timeout"), a.timeoutSeconds * 1000);
      ap.done = (ok, how) => {
        if (this.approval !== ap) return;
        this.approval = null; clearTimeout(timer); signal.removeEventListener("abort", onAbort);
        log({ ev: "approval", result: ok ? "allowed" : "denied", how, kind: req.kind, data: shown.data, ms: Date.now() - t0 });
        this.send({ approve_done: { id, allow: ok } });
        if (this.turn === t && how !== "cancelled") {
          if (ap.listening) { this.dropMic = true; this.lastMicAt = Date.now(); }   // the mic frames still in flight
          this.state("thinking");
          t.resumeTimeout?.();
        }
        resolve(ok);
      };
      signal.addEventListener("abort", onAbort, { once: true });
      this.approval = ap;
      this.send({ approve: { id, title: screenText(title, 90), kind: req.kind, touch, voice, secs: a.timeoutSeconds } });
      const spoken = speakable(screenText(shown.spoken || req.kind, 70));
      const listen = () => {
        if (this.approval !== ap) return;
        if (!voice) { this.state("thinking"); return; }
        ap.listening = true; ap.vad = this.approvalDetector(ap);
        this.send({ listen: true });                               // the device opens its mic once its speaker is quiet
      };
      this.d.tts.synth(touchOnly ? PHRASES[lang].approveTouch(spoken) : PHRASES[lang].approveAsk(spoken), lang, signal)
        .then(pcm => { if (this.approval !== ap) return; this.state("speaking"); this.queueAudio(pcm); return this.played(); })
        .then(listen, () => listen());                             // no spoken question: the card still asks
    });
  }
  // Mic audio while waiting for a spoken yes or no: each utterance goes to Hex; anything else keeps listening.
  private approvalAudio(ap: Approval, b: Uint8Array) {
    if (ap.busy || !ap.vad) return;
    if (ap.bytes < 6 * RATE * 2) { ap.audio.push(b); ap.bytes += b.byteLength; }
    ap.vad.push(b);
  }
  private approvalDetector(ap: Approval): Detector {
    return this.detector(end => {
      if (this.approval !== ap || ap.busy || end === "speech_start") return;
      this.approvalUtterance(ap, end);
    });
  }
  private approvalUtterance(ap: Approval, end: Exclude<VadEvent, null>) {
    const pcm = Buffer.concat(ap.audio);
    ap.audio = []; ap.bytes = 0; ap.vad = this.approvalDetector(ap);
    if (end === "no_speech") return;
    ap.busy = true;
    this.d.stt.transcribe(wav(pcm, RATE), AbortSignal.timeout(this.d.cfg.stt.timeoutSeconds * 1000)).then(text => {
      ap.busy = false;
      const yn = parseYesNo(text);
      if (yn) ap.done(yn === "yes", "voice");
    }, () => { ap.busy = false; });
  }

  // ---------- meeting mode ----------
  private startMeeting(lang: Lang) {
    const { cfg } = this.d, log = this.log;
    this.meetingLang = lang;
    this.meeting = new MeetingRecorder({ dir: cfg.meeting.dir, tz: cfg.timezone, chunkSeconds: cfg.meeting.chunkSeconds, thresholdDb: cfg.vad.thresholdDb,
      marginDb: cfg.vad.marginDb, timeoutMs: cfg.stt.timeoutSeconds * 1000, stt: this.d.stt, log, onStopCommand: () => { void this.stopMeeting("voice"); } });
    this.meetingTimer = setTimeout(() => { void this.stopMeeting("max_length"); }, cfg.meeting.maxMinutes * 60_000);
    this.dropMic = false;
    this.send({ meeting: { on: true, secs: 0 } });
    log({ ev: "meeting_start" });
  }
  meetingActive() { return this.meeting !== null; }
  // Stops the recording, completes the transcript and asks the agent for the summary (a turn of its own: the screen
  // thinks and shows "Summarising"; a tap cancels only the summary, the transcript stays).
  async stopMeeting(why: string, summarize = true) {
    const rec = this.meeting;
    if (!rec) return;
    this.meeting = null;
    if (this.meetingTimer) { clearTimeout(this.meetingTimer); this.meetingTimer = null; }
    this.send({ meeting: { on: false } });
    this.dropMic = true; this.lastMicAt = Date.now();
    const { cfg, brain } = this.d, log = this.log, lang = this.meetingLang, P = PHRASES[lang];
    log({ ev: "meeting_stop", why, ms: rec.elapsedMs() });
    if (!summarize) { await rec.stop(); return; }
    if (this.turn) this.stopTurn("meeting_stop");
    const t = this.newTurn("meeting", "answer");
    this.state("thinking");
    this.send({ status: screenText(P.summarizing, 60) });
    const r = await rec.stop();
    log({ ev: "meeting_saved", chunks: r.chunks, chars: r.text.length });
    if (this.turn !== t) return;
    if (!r.text.trim()) { this.send({ status: "" }); return this.speakAndEnd(t, P.meetingEmpty, lang, "meeting_empty", { kind: "meeting" }); }
    let summary = "";
    try {
      if (cfg.agent.session === "conversation") await brain.endConversation();   // the summary gets a session of its own
      // No tools for the summary: the brain refuses every permission request and the device tools refuse every call.
      this.toolsOff = true;
      try {
        await brain.turn({ text: summaryPrompt(r.text), persona: "", context: "", tools: false }, { onText: c => { summary += c; }, onDenied: () => {} },
                         AbortSignal.any([t.abort.signal, AbortSignal.timeout(cfg.meeting.summaryTimeoutSeconds * 1000)]));
      } finally { this.toolsOff = false; }
      if (!summary.trim()) throw new Error("empty summary");
      writeFileSync(join(r.dir, "summary.md"), summary.trim() + "\n", { mode: 0o600, flag: "wx" });
      if (cfg.agent.session === "conversation") await brain.endConversation();
    } catch (e) {
      if (t.abort.signal.aborted) return;
      log({ ev: "meeting_summary_failed", timeout: (e as Error).name === "TimeoutError" });
      this.send({ status: "" });
      return this.speakAndEnd(t, P.meetingNoSummary, lang, "meeting_no_summary", { kind: "meeting" });
    }
    if (this.turn !== t) return;
    this.send({ status: "" });
    this.noticeQ.add(P.meetingTitle, P.meetingCard, "low");
    this.sendNotice(this.noticeQ.recent(1)[0], true);
    return this.speakAndEnd(t, P.meetingSaved, lang, "meeting_saved", { kind: "meeting" });
  }

  // ---------- paced audio ----------
  private queueAudio(pcm: Uint8Array) { this.pacer.add(pcm); }
  private speechDrained() {
    if (!this.idleWhenDrained) return;
    this.idleWhenDrained = false;
    this.pacer.resetClock();
    this.state("idle");
    setTimeout(() => this.announceNext(), 0);
  }
  // Resolves once everything queued has been sent and should have played on the device.
  private played(): Promise<void> { return this.pacer.heard(PLAYED_MARGIN_MS); }
  private dropAudio() { this.pacer.clear(); }
  queuedMs() { return this.pacer.queuedMs(); }

  // ---------- wake words ----------
  // The wake-word models this device should hold (bots.ts wantFor); the device downloads what it lacks from /ww/bin,
  // drops what is not listed, and answers {"t":"ww",...}.
  // clips: the device may send recordings of wakes and near misses of these models (POST /ww/clip, wakeclips.ts).
  sendWakeModels(models: object[], max: number, clips = false) {
    const ww = { models, max, ...(clips ? { clips: true } : {}) };
    const manifest = JSON.stringify(ww);
    if (manifest === this.lastWakeManifest) return;
    this.lastWakeManifest = manifest;
    this.send({ ww });
  }
  botReady(wake: string) {
    const P = PHRASES[this.d.cfg.defaultLanguage];
    this.notify(wake, P.botReady(wake), "low");
  }
  tooManyBots(max: number, skipped: string[]) {
    const P = PHRASES[this.d.cfg.defaultLanguage];
    this.notify("OpenHomeHub", P.tooManyBots(max, skipped.join(", ")), "low");
  }

  // ---------- firmware ----------
  // Offers only the image stored for the board the device reported in hello.
  offerFirmware() {
    const dev = this.d.store.data.device, board = dev.board ?? DEFAULT_BOARD;
    const meta = this.d.firmware.meta(board);
    if (meta && dev.fw && newer(meta.version, dev.fw)) this.send({ ota: { version: meta.version, size: meta.size, md5: meta.md5, board } });
  }

  close() { if (this.meetingTimer) clearTimeout(this.meetingTimer); }
  // The device's token changed or it was unpaired (household.ts): the open connection ends; a new one needs the new token.
  disconnect(reason: string) { const ws = this.ws; if (ws) { try { ws.close(4401, reason); } catch { /* gone */ } this.detached(ws); } }
}
