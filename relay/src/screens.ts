// Screens the relay adds to a device's swipe pages: extensions without a firmware build. The relay defines them and the
// device only draws them (firmware ui_screens.cpp); no code runs on the device. Three sources set them: the agent's
// device tools (show_screen, remove_screen), the owner's scripts through the HTTP API (screenapi.ts) and the agent
// monitor (agentmonitor.ts).
//
// A screen is an id, a title, up to LIMITS.items items from a fixed set and up to LIMITS.buttons buttons:
//   value     a big value with a label and a unit ("PV now", "3.2", "kW")
//   text      one line of text (a notice)
//   row       a list row: a status dot (on, warn, off), a text and a short value on the right ("api: tests", "4m")
//   progress  a bar from 0 to 100 % with a label and an optional value text ("Battery", 76, "76 %")
// A button never runs anything by itself: a press sends its fixed question (`ask`) to the agent as a turn from the
// device it was pressed on (device.ts ask), so OpenCode stays the only actor. The question stays on the relay; the
// device knows only the button's label and its index.
//
// Input is checked once, here, where it enters (parseScreen): sizes, counts, and characters the device's fonts hold
// (logic.ts screenText: letters outside Latin-1 fold to their plain form; anything that would show as a box, such as an
// emoji, is refused). Inward everything is a typed Screen.
//
// Wire (relay -> device), only to devices whose hello announced "screens":{"max","items","buttons"} (protocol 4):
//   {"screen":{"id","title","items":[{"t":"value","l","v","u"},{"t":"text","x"},{"t":"row","x","v","d"},{"t":"bar","l","p","v"}],"buttons":["label",...]}}
//   {"screen_rm":"<id>"}
// Device -> relay: {"t":"screen_button","id":"<screen id>","b":<button index>}.
// A device forgets every relay screen when its connection drops; after hello the relay sends them all again.
// Logging: counts and sources only, never ids, titles or texts (relay/README.md, Privacy and logs).
import { screenText } from "./logic.ts";
import type { ToolDef } from "./tools.ts";

export type Dot = "on" | "warn" | "off";
export type Item =
  | { type: "value"; label: string; value: string; unit: string }
  | { type: "text"; text: string }
  | { type: "row"; text: string; value: string; dot: Dot | "" }
  | { type: "progress"; label: string; percent: number; value: string };
export type Button = { label: string; ask: string };
export type Screen = { id: string; title: string; items: Item[]; buttons: Button[] };
// What a device can show, from its hello: screens at once, items per screen, buttons per screen.
export type ScreenCaps = { max: number; items: number; buttons: number };
export type Source = "agent" | "api" | "monitor";

// Characters for texts; the firmware's buffers hold three bytes per character (firmware screens.h).
export const LIMITS = { screens: 8, items: 6, buttons: 2, id: 32, title: 24, label: 24, text: 48, value: 10, unit: 6, button: 16, ask: 300 } as const;
export const DOTS: readonly Dot[] = ["on", "warn", "off"];
export const ITEM_TYPES = ["value", "text", "row", "progress"] as const;
// Ids the relay keeps for its own screens (agentmonitor.ts).
export const RESERVED_IDS: readonly string[] = ["agents"];
const ID_RE = /^[a-z0-9][a-z0-9_-]{0,31}$/;

export type Parsed<T> = { ok: true; value: T } | { ok: false; error: string };
const fail = (error: string): { ok: false; error: string } => ({ ok: false, error });

// A text for the screen: a string of at most `max` characters, without control characters, every character one the
// fonts hold or fold to. Returns the text as the device will show it, or an error.
export function screenString(v: unknown, field: string, max: number, required: boolean): Parsed<string> {
  if (v === undefined || v === null || v === "") return required ? fail(`${field} is missing`) : { ok: true, value: "" };
  if (typeof v !== "string") return fail(`${field} must be a string`);
  if (/[\u0000-\u001f\u007f-\u009f\u2028\u2029]/.test(v)) return fail(`${field} contains a control character or a line break`);
  const bad = [...v.normalize("NFC")].find(ch => ch.trim() !== "" && screenText(ch, 4) === "");
  if (bad !== undefined) return fail(`${field} contains a character the device cannot show (U+${bad.codePointAt(0)!.toString(16).toUpperCase().padStart(4, "0")})`);
  const text = screenText(v, Number.MAX_SAFE_INTEGER);
  if (required && !text) return fail(`${field} is empty`);
  if ([...text].length > max) return fail(`${field} is longer than ${max} characters`);
  return { ok: true, value: text };
}

export function validId(id: unknown): id is string { return typeof id === "string" && ID_RE.test(id); }

function parseItem(v: unknown, at: string): Parsed<Item> {
  if (typeof v !== "object" || v === null || Array.isArray(v)) return fail(`${at} must be an object`);
  const o = v as Record<string, unknown>;
  const s = (k: string, max: number, req: boolean) => screenString(o[k], `${at}.${k}`, max, req);
  switch (o.type) {
    case "value": {
      const label = s("label", LIMITS.label, false), value = s("value", LIMITS.value, true), unit = s("unit", LIMITS.unit, false);
      for (const r of [label, value, unit]) if (!r.ok) return r;
      return { ok: true, value: { type: "value", label: label.ok ? label.value : "", value: value.ok ? value.value : "", unit: unit.ok ? unit.value : "" } };
    }
    case "text": {
      const text = s("text", LIMITS.text, true);
      return text.ok ? { ok: true, value: { type: "text", text: text.value } } : text;
    }
    case "row": {
      const text = s("text", LIMITS.text, true), value = s("value", LIMITS.value, false);
      for (const r of [text, value]) if (!r.ok) return r;
      if (o.dot !== undefined && o.dot !== "" && !DOTS.includes(o.dot as Dot)) return fail(`${at}.dot must be one of ${DOTS.join(", ")}`);
      return { ok: true, value: { type: "row", text: text.ok ? text.value : "", value: value.ok ? value.value : "", dot: (o.dot as Dot | undefined) ?? "" } };
    }
    case "progress": {
      const label = s("label", LIMITS.label, false), value = s("value", LIMITS.value, false);
      for (const r of [label, value]) if (!r.ok) return r;
      const p = o.percent;
      if (typeof p !== "number" || !Number.isFinite(p) || p < 0 || p > 100) return fail(`${at}.percent must be a number from 0 to 100`);
      return { ok: true, value: { type: "progress", label: label.ok ? label.value : "", percent: Math.round(p), value: value.ok ? value.value : "" } };
    }
    default:
      return fail(`${at}.type must be one of ${ITEM_TYPES.join(", ")}`);
  }
}

// A screen from outside (a tool call, an HTTP body): {title, items, buttons}. Refuses rather than cuts, so the sender
// learns what does not fit.
export function parseScreen(id: unknown, v: unknown): Parsed<Screen> {
  if (!validId(id)) return fail(`id must be 1 to ${LIMITS.id} characters a-z, 0-9, "_" and "-", starting with a letter or digit`);
  if (typeof v !== "object" || v === null || Array.isArray(v)) return fail("the screen must be an object with title, items and buttons");
  const o = v as Record<string, unknown>;
  const title = screenString(o.title, "title", LIMITS.title, true);
  if (!title.ok) return title;
  const itemsIn = o.items ?? [], buttonsIn = o.buttons ?? [];
  if (!Array.isArray(itemsIn)) return fail("items must be a list");
  if (!Array.isArray(buttonsIn)) return fail("buttons must be a list");
  if (itemsIn.length > LIMITS.items) return fail(`at most ${LIMITS.items} items`);
  if (buttonsIn.length > LIMITS.buttons) return fail(`at most ${LIMITS.buttons} buttons`);
  if (!itemsIn.length) return fail("a screen needs at least one item");
  const items: Item[] = [];
  for (const [i, x] of itemsIn.entries()) { const r = parseItem(x, `items[${i}]`); if (!r.ok) return r; items.push(r.value); }
  const buttons: Button[] = [];
  for (const [i, x] of buttonsIn.entries()) {
    const b = (typeof x === "object" && x !== null ? x : {}) as Record<string, unknown>;
    const label = screenString(b.label, `buttons[${i}].label`, LIMITS.button, true);
    if (!label.ok) return label;
    if (typeof b.ask !== "string" || !b.ask.trim()) return fail(`buttons[${i}].ask must be the question the agent gets when it is pressed`);
    if (b.ask.length > LIMITS.ask) return fail(`buttons[${i}].ask is longer than ${LIMITS.ask} characters`);
    buttons.push({ label: label.value, ask: b.ask.trim() });
  }
  return { ok: true, value: { id, title: title.value, items, buttons } };
}

// What a device's hello says it can show ("screens":{"max","items","buttons"}), capped at LIMITS. null: firmware that
// shows no relay screens (protocol 3 and older).
export function screenCaps(v: unknown): ScreenCaps | null {
  if (typeof v !== "object" || v === null) return null;
  const o = v as Record<string, unknown>;
  const n = (x: unknown, max: number) => Number.isInteger(x) && (x as number) > 0 ? Math.min(x as number, max) : 0;
  const caps = { max: n(o.max, LIMITS.screens), items: n(o.items, LIMITS.items), buttons: Number.isInteger(o.buttons) && (o.buttons as number) >= 0 ? Math.min(o.buttons as number, LIMITS.buttons) : 0 };
  return caps.max && caps.items ? caps : null;
}

// The message for one device, cut to what it can show.
export function wire(s: Screen, caps: ScreenCaps): object {
  const items = s.items.slice(0, caps.items).map(i =>
    i.type === "value" ? { t: "value", l: i.label, v: i.value, u: i.unit }
    : i.type === "text" ? { t: "text", x: i.text }
    : i.type === "row" ? { t: "row", x: i.text, v: i.value, d: i.dot }
    : { t: "bar", l: i.label, p: i.percent, v: i.value });
  return { screen: { id: s.id, title: s.title, items, buttons: s.buttons.slice(0, caps.buttons).map(b => b.label) } };
}

// ---- the board: which screens each device has -----------------------------------------------------------------------
// A device as the board sees it (household.ts): caps undefined while it has not said hello since the relay started.
export type ScreenDevice = { id: string; name: string; online(): boolean; caps(): ScreenCaps | null | undefined; send(msg: object): void };
// Per device: shown (sent now), later (kept; shown when the device connects), full (it has as many screens as it can
// show), old (its firmware shows no relay screens).
export type SetResult = { shown: string[]; later: string[]; full: string[]; old: string[] };
type Entry = { screen: Screen; source: Source; expires: number | null };

export class ScreenBoard {
  private byDev = new Map<string, Map<string, Entry>>();
  private sent = new Map<string, Map<string, string>>();      // per device: screen id -> the JSON it has now
  private timer: ReturnType<typeof setInterval>;
  private devices: () => ScreenDevice[];
  private log: (ev: object) => void;
  private now: () => number;
  constructor(devices: () => ScreenDevice[], log: (ev: object) => void, now: () => number = Date.now) {
    this.devices = devices; this.log = log; this.now = now;
    this.timer = setInterval(() => this.expire(), 5000);
    this.timer.unref?.();
  }
  private dev(id: string) { return this.devices().find(d => d.id === id); }
  private entries(id: string) { let m = this.byDev.get(id); if (!m) this.byDev.set(id, m = new Map()); return m; }

  // Sets (or replaces) a screen on these devices. ttlSeconds: it goes away by itself after this long (0: never).
  set(deviceIds: string[], screen: Screen, source: Source, ttlSeconds = 0): SetResult {
    const out: SetResult = { shown: [], later: [], full: [], old: [] }, json = JSON.stringify(screen);
    let changed = false;
    for (const id of deviceIds) {
      const d = this.dev(id);
      if (!d) continue;
      const caps = d.caps(), m = this.entries(id);
      if (caps === null) { out.old.push(d.name); continue; }
      if (!m.has(screen.id) && m.size >= (caps?.max ?? LIMITS.screens)) { out.full.push(d.name); continue; }
      if (JSON.stringify(m.get(screen.id)?.screen) !== json) changed = true;
      m.set(screen.id, { screen, source, expires: ttlSeconds > 0 ? this.now() + ttlSeconds * 1000 : null });
      if (d.online() && caps) { this.push(d, caps, screen); out.shown.push(d.name); } else out.later.push(d.name);
    }
    // The monitor sets its screen on every change of a session: logged only when what a device shows changed.
    if (changed || (source !== "monitor" && (out.full.length || out.old.length)))
      this.log({ ev: "screen_set", source, shown: out.shown.length, later: out.later.length, full: out.full.length, old: out.old.length, items: screen.items.length });
    return out;
  }
  // Removes a screen from these devices; returns the names of the devices that had it.
  remove(deviceIds: string[], screenId: string, source?: Source): string[] {
    const out: string[] = [];
    for (const id of deviceIds) {
      const m = this.byDev.get(id), e = m?.get(screenId);
      if (!m || !e || (source && e.source !== source)) continue;
      m.delete(screenId);
      const d = this.dev(id);
      if (d) { out.push(d.name); this.drop(d, screenId); }
    }
    if (out.length) this.log({ ev: "screen_removed", source: source ?? "any", devices: out.length });
    return out;
  }
  has(deviceId: string, screenId: string): boolean { return this.byDev.get(deviceId)?.has(screenId) ?? false; }
  screen(deviceId: string, screenId: string): Screen | undefined { return this.byDev.get(deviceId)?.get(screenId)?.screen; }
  // Every screen with the devices that have it (GET /api/screens).
  list(): { id: string; source: Source; devices: string[] }[] {
    const out = new Map<string, { id: string; source: Source; devices: string[] }>();
    for (const [dev, m] of this.byDev) for (const [id, e] of m) {
      const x = out.get(id) ?? { id, source: e.source, devices: [] };
      x.devices.push(this.dev(dev)?.name ?? dev); out.set(id, x);
    }
    return [...out.values()];
  }
  // A device said hello: it has no relay screens now; send it its own, up to what it can show.
  hello(deviceId: string) {
    this.sent.delete(deviceId);
    const d = this.dev(deviceId), caps = d?.caps();
    if (!d || !caps) return;
    let n = 0;
    for (const e of this.byDev.get(deviceId)?.values() ?? []) { if (n++ >= caps.max) break; this.push(d, caps, e.screen); }
  }
  // A button press on a device: the question it stands for, or null (no such screen or button there).
  ask(deviceId: string, screenId: string, button: number): string | null {
    const e = this.byDev.get(deviceId)?.get(screenId);
    return e && Number.isInteger(button) && button >= 0 ? e.screen.buttons[button]?.ask ?? null : null;
  }
  close() { clearInterval(this.timer); }

  private push(d: ScreenDevice, caps: ScreenCaps, s: Screen) {
    const msg = wire(s, caps), json = JSON.stringify(msg);
    let sent = this.sent.get(d.id);
    if (!sent) this.sent.set(d.id, sent = new Map());
    if (sent.get(s.id) === json) return;                      // the device shows exactly this already
    sent.set(s.id, json);
    d.send(msg);
  }
  private drop(d: ScreenDevice, screenId: string) {
    this.sent.get(d.id)?.delete(screenId);
    if (d.online() && d.caps()) d.send({ screen_rm: screenId });
  }
  private expire() {
    const now = this.now();
    for (const [dev, m] of this.byDev) for (const [id, e] of m)
      if (e.expires !== null && e.expires <= now) { m.delete(id); const d = this.dev(dev); if (d) this.drop(d, id); this.log({ ev: "screen_expired", source: e.source }); }
  }
}

// ---- the agent's tools ------------------------------------------------------------------------------------------------
const ITEM_SCHEMA = {
  type: "object",
  properties: {
    type: { type: "string", enum: [...ITEM_TYPES], description: "value: a big number with label and unit; text: one line; row: a list row with a status dot and a short value on the right; progress: a bar 0-100." },
    label: { type: "string", description: `value and progress: what it is (up to ${LIMITS.label} characters).` },
    value: { type: "string", description: `value (required), row and progress: the short value, e.g. "3.2", "4m", "76 %" (up to ${LIMITS.value} characters).` },
    unit: { type: "string", description: `value: the unit, e.g. "kW" (up to ${LIMITS.unit} characters).` },
    text: { type: "string", description: `text and row: the line (up to ${LIMITS.text} characters).` },
    dot: { type: "string", enum: [...DOTS], description: "row: on (amber), warn (coral, needs attention) or off (dim)." },
    percent: { type: "number", minimum: 0, maximum: 100, description: "progress: 0 to 100." },
  },
  required: ["type"],
};
export const SCREEN_TOOLS: ToolDef[] = [
  { name: "show_screen", description: `Show or update an extra swipe screen on the desk device (or other devices): a title and up to ${LIMITS.items} items (big values, text lines, list rows with a status dot, progress bars) and up to ${LIMITS.buttons} buttons. A button only asks you its fixed question as a new turn from that device when pressed; it never acts by itself. The same id replaces the screen. Only characters of Latin scripts, no emoji. Small devices show fewer items and one button.`,
    inputSchema: { type: "object", properties: {
      id: { type: "string", description: "Short id, a-z 0-9 _ -, e.g. 'shopping'." },
      title: { type: "string", description: `Up to ${LIMITS.title} characters.` },
      items: { type: "array", items: ITEM_SCHEMA, maxItems: LIMITS.items },
      buttons: { type: "array", maxItems: LIMITS.buttons, items: { type: "object", properties: {
        label: { type: "string", description: `Up to ${LIMITS.button} characters.` },
        ask: { type: "string", description: "The question you get, as if spoken on that device, when the button is pressed." } }, required: ["label", "ask"] } },
      target: { type: "string", description: "Omit for this device; else a device name, a room or 'all'." },
      minutes: { type: "number", minimum: 0, description: "Remove it by itself after this many minutes (0 or omitted: keep it)." } },
      required: ["id", "title", "items"] } },
  { name: "remove_screen", description: "Remove an extra screen that show_screen put on the desk device (or other devices).",
    inputSchema: { type: "object", properties: { id: { type: "string" }, target: { type: "string", description: "Omit for this device; else a device name, a room or 'all'." } }, required: ["id"] } },
];
export const SCREEN_TOOL_NAMES: readonly string[] = SCREEN_TOOLS.map(t => t.name);

// What the tools need: the devices a target names (household.ts match; "" is the device that asked) and the board.
export type ScreenHost = { board: ScreenBoard; match(from: string, target: string): string[] | null };

// One screen tool call, answered in a sentence for the agent.
export function runScreenTool(name: string, a: Record<string, unknown>, from: string, host: ScreenHost | undefined): string {
  if (!host) return "Extra screens are not available here.";
  const ids = host.match(from, typeof a.target === "string" ? a.target : "");
  if (!ids) return "No device matches that target. list_devices has the names and rooms.";
  if (RESERVED_IDS.includes(String(a.id))) return `The id "${String(a.id)}" belongs to the relay; pick another one.`;
  if (name === "remove_screen") {
    if (!validId(a.id)) return "Give the id of the screen to remove.";
    const gone = host.board.remove(ids, a.id);
    return gone.length ? `Removed from ${gone.join(", ")}.` : "No such screen there.";
  }
  const p = parseScreen(a.id, a);
  if (!p.ok) return `The screen was not shown: ${p.error}.`;
  const minutes = typeof a.minutes === "number" && Number.isFinite(a.minutes) && a.minutes > 0 ? Math.min(a.minutes, 7 * 24 * 60) : 0;
  const r = host.board.set(ids, p.value, "agent", minutes * 60);
  return [r.shown.length ? `Shown on ${r.shown.join(", ")}; the owner swipes left to see it.` : "",
          r.later.length ? `Not connected, shown when back: ${r.later.join(", ")}.` : "",
          r.full.length ? `Not shown on ${r.full.join(", ")}: it has as many extra screens as it can show; remove one first.` : "",
          r.old.length ? `Not shown on ${r.old.join(", ")}: its firmware cannot show extra screens.` : ""].filter(Boolean).join(" ") || "Nothing was shown.";
}
