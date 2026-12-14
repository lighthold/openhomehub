// Bots: the owner's OpenCode agents that answer to a wake word of their own. An agent whose description carries the tag
// #openhomehub is a bot; its wake word is the agent's name, or what follows the tag: "#openhomehub:Kira",
// "#openhomehub:Hey_Kira" ("_" is a space), "#openhomehub:Kira:en" (the language the wake word is trained for;
// default: defaultLanguage). OpenCode's built-in agents (build, plan, ...) never are, tag or not. discovery.ts finds
// them; this file keeps the list (<data>/bots/bots.json), trains a wake-word model for each new name (wakeword.ts, one at a time), and decides which
// models each device holds. The default bot is the relay's own "orb" agent with the shipped "Okay Nabu" model.
//
// The life of a bot: found -> training -> trained (a signed model) -> delivered to every device it may run on -> active on
// a device once that device reports it loaded the model (then "Kira ist bereit" shows there). Until then the name does
// nothing: there is no fallback that listens for it some other way. A new wake word for a bot (renamed tag) is
// trained while the old model stays on the devices; a device drops the old one only after it loaded the new one.
// A bot whose agent is gone is removed at once: training stops, the devices drop its model, its conversations end.
import { mkdirSync, readFileSync, renameSync, rmSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import type * as acp from "@agentclientprotocol/sdk";
import type { Brain, TurnHooks, TurnInput } from "./brain.ts";
import { fitsWakeStore } from "./wakeword.ts";

export type Lang = "de" | "en";
export const DEFAULT_BOT = "orb";
const STORE_ERROR = "The wake model needs an agent ID of 1 to 48 UTF-8 bytes without a null character.";
// OpenCode's own agents: never bots, even with the tag.
const BUILT_IN = new Set(["build", "plan", "general", "explore", "compaction", "summary", "title", DEFAULT_BOT]);

// A bot as discovery found it: the OpenCode agent id and the wake word it asks for.
export type Found = { agent: string; wake: string; lang?: Lang };

// "#openhomehub", "#openhomehub:Kira", "#openhomehub:Hey_Kira:en". Returns null without the tag. The tag from before
// the rename, #deskorb, is taken the same way, so agents tagged then stay bots.
export function parseTag(description: string | null | undefined): { wake?: string; lang?: Lang } | null {
  const m = /(?:^|\s)#(?:openhomehub|deskorb)(?::([^\s:#]*))?(?::(de|en))?(?=\s|$|[.,;!?)])/i.exec(description ?? "");
  if (!m) return null;
  const wake = m[1] ? m[1].replace(/_/g, " ").trim() : undefined;
  return { ...(wake ? { wake } : {}), ...(m[2] ? { lang: m[2].toLowerCase() as Lang } : {}) };
}

// A wake word the trainer can take: letters (any script with Latin letters, umlauts), spaces, "-" and "'", 2 to 40 chars.
export function wakeProblem(wake: string): string | null {
  if (!/^[\p{L}][\p{L}' -]{1,39}$/u.test(wake)) return `"${wake.slice(0, 40)}" is not a wake word: use 2 to 40 letters (spaces, "-" and "'" allowed)`;
  return null;
}

type ModeEntry = { value: string; name?: string; description?: string | null };
// The bots among the agents an ACP session offers: the session config option of category "mode" (configOptions; an
// option may come in groups), else the older session modes list.
export function botsFromSession(configOptions?: acp.SessionConfigOption[] | null, modes?: acp.SessionModeState | null): Found[] | null {
  let entries: ModeEntry[] | null = null;
  const opt = (configOptions ?? []).find(o => o.category === "mode") ?? (configOptions ?? []).find(o => o.id === "mode");
  if (opt && opt.type === "select") {
    entries = (opt.options as ({ value: string; name?: string; description?: string | null } | { group: string; options: ModeEntry[] })[])
      .flatMap(o => "options" in o ? o.options : [o]);
  } else if (modes?.availableModes) entries = modes.availableModes.map(m => ({ value: m.id, name: m.name, description: m.description }));
  if (!entries) return null;
  const out: Found[] = [];
  for (const e of entries) {
    const tag = parseTag(e.description);
    if (!tag || BUILT_IN.has(e.value.toLowerCase())) continue;
    const wake = tag.wake ?? (e.name && e.name !== e.value ? e.name : e.value.replace(/[_-]+/g, " "));
    out.push({ agent: e.value, wake: wake.charAt(0).toUpperCase() + wake.slice(1), ...(tag.lang ? { lang: tag.lang } : {}) });
  }
  return out;
}

// A trained, signed wake-word model (microWakeWord, streaming int8 TFLite).
export type WakeModel = {
  id: string;            // the first 16 hex digits of the file's SHA-256
  file: string;          // where the .tflite lies
  wake: string; lang: Lang;
  size: number; sha256: string; sig: string;
  cutoff: number;        // probability cutoff 0..255 (the device compares the window mean of uint8 outputs)
  window: number;        // sliding window size in 30 ms steps
  arena: number;         // tensor arena bytes the device should reserve (0: the device's default)
  quality?: { recall: number; faPerHour: number; nearMiss: number };
  at: string;
};
export type BotRecord = {
  agent: string; wake: string; lang: Lang;
  models: WakeModel[];                      // newest last, plus predecessors still confirmed on devices
  training?: { wake: string; lang: Lang; started: string };
  failed?: { wake: string; lang: Lang; error: string; at: string };
  ready: Record<string, string>;            // device id -> the model id that device last confirmed
  builtin?: boolean;                        // the default bot: never trained, never removed
  added: string;
};

// The wake-word model a device is told to hold: what it downloads, checks and loads.
export type WantModel = { id: string; bot: string; wake: string; size: number; sha256: string; sig: string; cutoff: number; window: number; arena: number };

// retrain: the same wake word again with the household's own recordings (wakeclips.ts); kept only if it is not worse.
export type TrainJob = { agent: string; wake: string; lang: Lang; retrain?: true };
export type Trainer = (job: TrainJob, signal: AbortSignal, progress: (step: string) => void) => Promise<Omit<WakeModel, "wake" | "lang" | "at">>;

export type BotEvent =
  | { ev: "bot_added" | "bot_removed" | "bot_renamed" | "bot_training" | "bot_trained" | "bot_train_failed" | "bot_retrain_kept_old"; agent: string; wake: string; error?: string }
  | { ev: "bots_changed" };

// Wake-word models one device can run at once: the slots in its flash store, and the CPU (every model runs every 30 ms).
// Measured on the bench where noted, else estimated in tools/wakeword/README.md. A device reports its own slot count in
// hello ("ww":{"slots":n}); the smaller number counts.
export const BOARD_WAKE_LIMIT: Record<string, number> = { orb: 6, cube: 6, "orb-mini": 3, "cube-mini": 3 };
export const wakeLimit = (board: string, reported?: number) =>
  Math.max(1, Math.min(BOARD_WAKE_LIMIT[board] ?? 3, reported && reported > 0 ? reported : Infinity));

export class BotRegistry {
  private file: string;
  private list: BotRecord[] = [];
  private queue: TrainJob[] = [];
  private running: { job: TrainJob; abort: AbortController } | null = null;
  private d: { dir: string; defaultModel: WakeModel | null; defaultLanguage: Lang; train: Trainer; emit(e: BotEvent): void; now?(): Date };

  constructor(d: BotRegistry["d"]) {
    this.d = d;
    this.file = join(d.dir, "bots.json");
    try { this.list = (JSON.parse(readFileSync(this.file, "utf8")) as { bots: BotRecord[] }).bots.filter(b => !b.builtin); } catch { /* first start */ }
    for (const b of this.list) {
      b.ready ??= {};
      delete b.training;
      if (!fitsWakeStore(b.agent)) b.failed = { wake: b.wake, lang: b.lang, error: STORE_ERROR, at: this.now() };
    }
    const m = d.defaultModel;
    this.list.unshift({ agent: DEFAULT_BOT, wake: m?.wake ?? "Okay Nabu", lang: m?.lang ?? "en", models: m ? [m] : [], ready: this.readyOf(DEFAULT_BOT), builtin: true, added: "" });
    // Bots whose training a restart cut off: again.
    for (const b of this.list) if (!b.builtin && !b.failed && (b.models.at(-1)?.wake !== b.wake || !b.models.length)) this.enqueue(b);
  }
  private readyOf(agent: string): Record<string, string> {
    try { return (JSON.parse(readFileSync(this.file, "utf8")) as { ready?: Record<string, Record<string, string>> }).ready?.[agent] ?? {}; } catch { return {}; }
  }
  private now() { return (this.d.now?.() ?? new Date()).toISOString(); }
  private save() {
    mkdirSync(this.d.dir, { recursive: true });
    const def = this.list.find(b => b.builtin)!;
    writeFileSync(this.file + ".tmp", JSON.stringify({ bots: this.list.filter(b => !b.builtin), ready: { [DEFAULT_BOT]: def.ready } }, null, 1), { mode: 0o600 });
    renameSync(this.file + ".tmp", this.file);
  }

  bots(): readonly BotRecord[] { return this.list; }
  get(agent: string): BotRecord | undefined { return this.list.find(b => b.agent === agent); }
  // A bot that can be woken somewhere: it has a model.
  usable(agent: string): boolean { return !!this.get(agent)?.models.length; }
  busy(): TrainJob | null { return this.running?.job ?? null; }

  // The full list from discovery. Adds new bots, retrains renamed ones, removes those that are gone.
  sync(found: Found[]) {
    const seen = new Set<string>();
    let changed = false;
    for (const f of found) {
      if (seen.has(f.agent) || f.agent === DEFAULT_BOT) continue;
      seen.add(f.agent);
      const lang = f.lang ?? this.d.defaultLanguage;
      const problem = fitsWakeStore(f.agent) ? wakeProblem(f.wake) : STORE_ERROR;
      let b = this.get(f.agent);
      if (!b) {
        b = { agent: f.agent, wake: f.wake, lang, models: [], ready: {}, added: this.now() };
        this.list.push(b); changed = true;
        this.d.emit({ ev: "bot_added", agent: b.agent, wake: b.wake });
      } else if (b.wake === f.wake && b.lang === lang) continue;
      else {
        this.d.emit({ ev: "bot_renamed", agent: b.agent, wake: f.wake });
        b.wake = f.wake; b.lang = lang; delete b.failed; changed = true;
        if (this.running?.job.agent === b.agent) this.running.abort.abort(new Error("renamed"));
        this.queue = this.queue.filter(j => j.agent !== b!.agent);
      }
      if (problem) { b.failed = { wake: b.wake, lang, error: problem, at: this.now() }; this.d.emit({ ev: "bot_train_failed", agent: b.agent, wake: b.wake, error: problem }); continue; }
      // The newest model already speaks this wake word (a rename back): nothing to train.
      if (b.models.at(-1)?.wake === b.wake && b.models.at(-1)?.lang === lang) continue;
      this.enqueue(b);
    }
    for (const b of [...this.list]) if (!b.builtin && !seen.has(b.agent)) { this.remove(b); changed = true; }
    if (changed) { this.save(); this.d.emit({ ev: "bots_changed" }); }
  }

  private remove(b: BotRecord) {
    this.list = this.list.filter(x => x !== b);
    this.queue = this.queue.filter(j => j.agent !== b.agent);
    if (this.running?.job.agent === b.agent) this.running.abort.abort(new Error("removed"));
    for (const m of b.models) this.removeUnused(m.file);
    this.d.emit({ ev: "bot_removed", agent: b.agent, wake: b.wake });
  }

  private enqueue(b: BotRecord, retrain = false) {
    this.queue = this.queue.filter(j => j.agent !== b.agent);
    this.queue.push({ agent: b.agent, wake: b.wake, lang: b.lang, ...(retrain ? { retrain: true as const } : {}) });
    queueMicrotask(() => this.next());
  }
  // Trains a bot's current wake word again (new personal recordings). False if there is nothing to retrain or it is
  // queued or training already.
  retrain(agent: string): boolean {
    const b = this.get(agent);
    if (!b || b.builtin || b.failed || !b.models.length || b.models.at(-1)!.wake !== b.wake) return false;
    if (this.running?.job.agent === agent || this.queue.some(j => j.agent === agent)) return false;
    this.enqueue(b, true);
    return true;
  }
  // Trains one name at a time (a run takes most of the Mac's cores).
  private async next(): Promise<void> {
    if (this.running) return;
    const job = this.queue.shift();
    if (!job) return;
    const b = this.get(job.agent);
    if (!b || b.wake !== job.wake) return this.next();
    const abort = new AbortController();
    this.running = { job, abort };
    b.training = { wake: job.wake, lang: job.lang, started: this.now() };
    this.d.emit({ ev: "bot_training", agent: b.agent, wake: job.wake });
    try {
      const m = await this.d.train(job, abort.signal, () => {});
      const cur = this.get(job.agent);
      if (abort.signal.aborted || !cur || cur.wake !== job.wake) { this.removeUnused(m.file); return; }
      delete cur.training; delete cur.failed;
      // A retraining replaces the model only if it is not worse on the same test sets (recall within 2 points and no
      // more false accepts than the target allows, or fewer than before).
      const old = cur.models.at(-1)?.quality, q = m.quality;
      if (job.retrain && old && (!q || q.recall < old.recall - 0.02 || q.faPerHour > Math.max(old.faPerHour, 0.5))) {
        this.removeUnused(m.file);
        this.d.emit({ ev: "bot_retrain_kept_old", agent: cur.agent, wake: job.wake });
        return;
      }
      const model: WakeModel = { ...m, wake: job.wake, lang: job.lang, at: this.now() };
      cur.models = [...cur.models.filter(x => x.id !== model.id), model];
      this.prune(cur);
      this.save();
      this.d.emit({ ev: "bot_trained", agent: cur.agent, wake: job.wake });
      this.d.emit({ ev: "bots_changed" });
    } catch (e) {
      const cur = this.get(job.agent);
      if (cur) delete cur.training;
      if (!abort.signal.aborted && cur) {
        const error = (e as Error).message.slice(0, 300);
        cur.failed = { wake: job.wake, lang: job.lang, error, at: this.now() };
        this.save();
        this.d.emit({ ev: "bot_train_failed", agent: cur.agent, wake: job.wake, error });
      }
    } finally {
      this.running = null;
      void this.next();
    }
  }

  private removeUnused(file: string) {
    if (!this.list.some(b => b.models.some(m => m.file === file))) rmSync(file, { force: true });
  }

  private prune(b: BotRecord) {
    const confirmed = new Set(Object.values(b.ready));
    const previous = b.models;
    b.models = previous.filter((m, i) => i >= previous.length - 2 || confirmed.has(m.id));
    for (const m of previous) if (!b.models.includes(m)) this.removeUnused(m.file);
  }

  // The models a device should hold, in priority order (the default bot first, then bots in the order they were
  // added), cut to the device's limit. allowed: devices[].bots (null: every bot). loaded: what the device reported.
  // A bot whose wake word is being replaced keeps its old model there until the device has loaded the new one.
  wantFor(dev: string, allowed: string[] | null, limit: number, loaded: ReadonlySet<string>): { models: WantModel[]; skipped: string[] } {
    const models: WantModel[] = [], skipped: string[] = [];
    let bots = 0;
    for (const b of this.list) {
      // The default bot is on every device; devices[].bots limits the others.
      if (!b.models.length || !fitsWakeStore(b.agent) || (!b.builtin && allowed && !allowed.includes(b.agent))) continue;
      if (bots >= limit) { skipped.push(b.wake); continue; }
      bots++;
      const newest = b.models.at(-1)!;
      const prev = b.models.findLast(m => loaded.has(m.id)) ?? b.models.at(-2);
      const keep = prev && !loaded.has(newest.id) ? [prev, newest] : [newest];
      for (const m of keep) models.push({ id: m.id, bot: b.agent, wake: m.wake, size: m.size, sha256: m.sha256, sig: m.sig, cutoff: m.cutoff, window: m.window, arena: m.arena });
    }
    return { models, skipped };
  }

  // The device loaded these models. Returns the bots that became ready there with a new wake word (to announce).
  confirm(dev: string, loaded: ReadonlySet<string>): BotRecord[] {
    const fresh: BotRecord[] = [];
    let changed = false;
    for (const b of this.list) {
      const current = b.models.findLast(m => loaded.has(m.id));
      if (!current || b.ready[dev] === current.id) continue;
      const before = b.models.find(m => m.id === b.ready[dev]);
      b.ready[dev] = current.id;
      changed = true;
      if (current === b.models.at(-1) && before?.wake !== current.wake) fresh.push(b);
      this.prune(b);
    }
    if (changed) this.save();
    return fresh;
  }
  // The model a wake event names belongs to this bot (and the bot still exists).
  botOfModel(id: string): string | null {
    return this.list.find(b => b.models.some(m => m.id === id))?.agent ?? null;
  }
  model(id: string): WakeModel | undefined { return this.list.flatMap(b => b.models).find(m => m.id === id); }

  close() { this.queue = []; this.running?.abort.abort(new Error("relay stopping")); }
}

// One brain per bot for a device (or a conversation group): a turn goes to the conversation of the bot that was woken.
// Each bot's brain is its own agent process and conversation, made on first use; idle rules apply per bot. drop() ends
// a removed bot's conversations and stops its process.
export class BotRouter implements Brain {
  private brains = new Map<string, Brain>();
  private last = DEFAULT_BOT;
  private make: (bot: string) => Brain;
  constructor(make: (bot: string) => Brain) { this.make = make; this.brain(DEFAULT_BOT); }
  private brain(bot: string): Brain {
    let b = this.brains.get(bot);
    if (!b) { b = this.make(bot); this.brains.set(bot, b); }
    return b;
  }
  turn(input: TurnInput, hooks: TurnHooks, signal: AbortSignal) {
    const bot = input.bot || DEFAULT_BOT;
    this.last = bot;
    return this.brain(bot).turn(input, hooks, signal);
  }
  // "Neues Gespräch" and the end of a conversation concern the bot spoken to last.
  endConversation() { return this.brains.get(this.last)?.endConversation() ?? Promise.resolve(); }
  newConversation() {
    const b = this.brain(this.last);
    return b.newConversation?.() ?? b.endConversation().then(() => true);
  }
  has(bot: string) { return this.brains.has(bot); }
  async drop(bot: string) {
    const b = this.brains.get(bot);
    if (!b) return;
    this.brains.delete(bot);
    if (this.last === bot) this.last = DEFAULT_BOT;
    await b.close().catch(() => {});
  }
  async close() { await Promise.all([...this.brains.values()].map(b => b.close().catch(() => {}))); this.brains.clear(); }
}
