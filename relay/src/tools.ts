// The device tools the agent can call (through the relay's MCP server, mcp.ts): time, weather, alarms, timer, volume,
// the camera, Matter pairing and switches, the smart home, notifications on the screen, quick notes, the personal
// settings, extra swipe screens (show_screen, remove_screen: screens.ts), and in a household of several devices the other
// devices (list_devices) and messages to them (announce). Results are short English sentences for the agent to put into words; the camera returns the picture
// itself. Nothing a tool sees or hears is logged; notes are the only thing written to disk (notes.ts).
import type { Config } from "./config.ts";
import type { Control, ControlResult } from "./controls.ts";
import { cToF, sayDuration, wxText } from "./logic.ts";
import type { Notes, NoteBy } from "./notes.ts";
import { asPriority, type Notice, type Priority } from "./notices.ts";
import type { DeviceInfo } from "./persona.ts";
import { SCREEN_TOOLS, SCREEN_TOOL_NAMES } from "./screens.ts";
import type { Alarm } from "./store.ts";
import { ENGINES, type Engine } from "./tts.ts";

export type Snap = { jpeg?: Uint8Array; err?: string };
export type HomeAnswer = { ok?: boolean; type?: string; speech?: string; code?: string; err?: string };
export type ToolResult = { text: string; image?: { data: Uint8Array; mimeType: string } };
export type DeviceSummary = { id: string; name: string; room: string; online: boolean; self: boolean };
// sent: the devices that got the message; offline: matched but not connected (they show the card when back, unspoken);
// unknown: no device matches the target.
export type AnnounceResult = { sent: string[]; offline: string[]; unknown: boolean };

// What the tools need from the device session (device.ts).
export interface DeviceLink {
  online(): boolean;
  inTurn(): boolean;                        // a spoken turn on the device is in progress
  info(): DeviceInfo;
  send(msg: object): void;
  alarms(): Alarm[];
  timerEnds(): number;
  matterSwitches(): readonly string[];
  control(command: Control): Promise<ControlResult>;
  requestSnap(): Promise<Snap>;
  requestHome(text: string, lang: string): Promise<HomeAnswer>;
  notify(title: string, body: string, priority: Priority): Notice;
  notices(limit: number): Notice[];          // newest first; marks them seen
  notes: Notes;
  noteBy?(): NoteBy | undefined;            // which device takes a note (the household shares one notebook)
  devices?(): DeviceSummary[];               // every device of the household, this one marked self
  announce?(target: string, text: string): AnnounceResult;
  personalize(req: PersonalRequest): PersonalResult;
  screenTool?(name: string, args: Record<string, unknown>): string;   // show_screen, remove_screen (screens.ts)
}

export type PersonalRequest = { name?: string; eyeColor?: string; accentColor?: string; voice?: string; rate?: number; engine?: Engine };
export type PersonalResult = { ok: boolean; code: "ok" | "bad_name" | "bad_color" | "bad_rate" | "unknown_voice" | "wrong_language" | "unknown_engine" | "engine_unavailable" | "nothing";
                               message: string; slot?: "de" | "en" };

export type ToolDef = { name: string; description: string; inputSchema: { type: "object"; properties: Record<string, object>; required?: string[] } };
const obj = (properties: Record<string, object> = {}, required?: string[]): ToolDef["inputSchema"] => ({ type: "object", properties, ...(required ? { required } : {}) });

export function toolDefs(d: DeviceInfo): ToolDef[] {
  const t: ToolDef[] = [
    { name: "get_time", description: "Current local date and time at home.", inputSchema: obj() },
    { name: "get_weather", description: "Current weather at home, today's high/low and tomorrow's forecast.", inputSchema: obj() },
    { name: "set_alarm", description: "Set an alarm on the desk device. It rings until someone taps it (or, on the small devices, says \"Stopp\").",
      inputSchema: obj({ time: { type: "string", description: "24-hour local time HH:MM, e.g. 06:30" }, label: { type: "string" } }, ["time"]) },
    { name: "cancel_alarm", description: "Cancel an alarm on the desk device by time, or all alarms.", inputSchema: obj({ time: { type: "string", description: "HH:MM, or 'all'" } }, ["time"]) },
    { name: "list_alarms", description: "List the alarms set on the desk device.", inputSchema: obj() },
    { name: "set_timer", description: "Start a countdown timer on the desk device (one at a time; a new one replaces the old). It rings when it runs out.",
      inputSchema: obj({ minutes: { type: "number" }, seconds: { type: "number" } }) },
    { name: "cancel_timer", description: "Stop the countdown timer on the desk device.", inputSchema: obj() },
    { name: "check_timer", description: "How much time is left on the desk device's countdown timer.", inputSchema: obj() },
    { name: "set_volume", description: "Change the desk device's speaker volume (10 levels). Use 'up'/'down' for one step, or 'set' with a level 1-10 (6 is normal).",
      inputSchema: obj({ change: { type: "string", enum: ["up", "down", "set"] }, level: { type: "integer", minimum: 1, maximum: 10 } }, ["change"]) },
    { name: "notify", description: "Show a notification card on the desk device's screen for the owner: something they should know (a finished task, a reminder, a result). priority low = card only, normal = card and a chime, high = card, chime and read out loud. Missed ones stay in a list on the device. Works even while nobody talks to the device.",
      inputSchema: obj({ title: { type: "string", description: "A few words, shown large." }, body: { type: "string", description: "One or two short sentences." },
                         priority: { type: "string", enum: ["low", "normal", "high"] } }, ["title"]) },
    { name: "list_notifications", description: "The latest notifications shown on the desk device, newest first, with whether the owner has seen them. Marks them as seen.", inputSchema: obj() },
    { name: "add_note", description: "Save a quick note for the owner (a markdown file on their Mac). Use it when asked to note, remember or write down something.",
      inputSchema: obj({ text: { type: "string", description: "The note, in the owner's words." } }, ["text"]) },
    { name: "list_notes", description: "The owner's quick notes, newest first, with id, time and text. Optional words to search for.",
      inputSchema: obj({ query: { type: "string" }, limit: { type: "integer", minimum: 1, maximum: 50 } }) },
    { name: "read_note", description: "One quick note in full, by the id list_notes gave.", inputSchema: obj({ id: { type: "string" } }, ["id"]) },
    { name: "personalize", description: "Change the desk device's name, eye or accent colour, or the voice (the voice engine, a voice name and/or the speaking rate in words per minute, 0 = normal). Only when the owner asks for it.",
      inputSchema: obj({ name: { type: "string" }, eye_color: { type: "string", description: "#RRGGBB" }, accent_color: { type: "string", description: "#RRGGBB" },
                         engine: { type: "string", enum: [...ENGINES], description: "qwen (the local Qwen3-TTS voice), macos (the Mac's voices), elevenlabs or fishaudio (cloud voices with the owner's API key)." },
                         voice: { type: "string", description: "A Qwen speaker (eric, ryan, aiden, dylan, serena, vivian, sohee, ono_anna, uncle_fu) or a macOS voice name, e.g. Anna or Samantha." },
                         speech_rate: { type: "integer", minimum: 0, maximum: 320 } }) },
    ...SCREEN_TOOLS,
  ];
  if (d.household) {
    t.push({ name: "list_devices", description: "The desk devices in this home: name, room, whether each is connected, and which one you are talking through.", inputSchema: obj() });
    t.push({ name: "announce", description: "Say a short message out loud on other desk devices in the home and show it as a card there, e.g. 'tell the kids' room dinner is ready'. Never plays on the device you are talking through.",
      inputSchema: obj({ target: { type: "string", description: "A device name, a room, or 'all' (every other device). list_devices has the names and rooms." },
                         text: { type: "string", description: "The message as it should be heard there: one or two short sentences in the language of the household." } }, ["target", "text"]) });
  }
  if (d.camera)
    t.push({ name: "look", description: "Take one picture with the desk device's camera and look at it. Use it when asked what is in front of the device, what something is or what is written on something held up. Only works while the person is talking to the device.",
      inputSchema: obj({ question: { type: "string", description: "What the person wants to know about what is in front of the camera, in their words." } }) });
  if (d.matter)
    t.push({ name: "show_matter_code", description: "Show the Matter pairing QR code and setup code on the desk device's screen, to add it to Apple Home, Google Home, Alexa or Home Assistant. It appears when this conversation ends and stays up for 15 minutes or until tapped.",
      inputSchema: obj() });
  if (d.switches) {
    t.push({ name: "list_matter_switches", description: "List the owner-approved Matter switch aliases of this device.", inputSchema: obj() });
    t.push({ name: "set_matter_switch", description: "Request on or off for one owner-approved light or low-risk plug. Use its exact alias from list_matter_switches. Never use for locks, heaters or safety equipment.",
      inputSchema: obj({ name: { type: "string", description: "Exact alias." }, on: { type: "boolean" } }, ["name", "on"]) });
  }
  if (d.home)
    t.push({ name: "home_control", description: "Switch or ask about lights, plugs, switches, blinds, heating and other smart-home devices through the owner's Home Assistant: turn on/off, dim, open/close, set a temperature, or ask what is on, open or how warm it is. One call per request.",
      inputSchema: obj({
        text: { type: "string", description: "The request as one short plain command or question in the language the person spoke, with the device or room names they used, e.g. 'turn off the desk lamp' or 'Schalte das Licht im Wohnzimmer aus'." },
        language: { type: "string", enum: ["de", "en"], description: "The language of text." } }, ["text"]) });
  return t;
}

// Every device tool's name, whatever the device can do (brain.ts auto-approves only these exact names).
export const DEVICE_TOOL_NAMES: readonly string[] = toolDefs({ camera: true, home: true, matter: true, switches: true, touch: true, household: true }).map(t => t.name);

// 24-hour clock, e.g. "Sunday 6 December at 16:30".
export function localNow(tz: string, d = new Date()): string {
  return d.toLocaleString("en-GB", { timeZone: tz, weekday: "long", month: "long", day: "numeric", hour: "2-digit", minute: "2-digit", hourCycle: "h23" });
}

export async function runTool(name: string, a: Record<string, unknown>, dev: DeviceLink, cfg: Config, log: (ev: object) => void): Promise<ToolResult> {
  const text = (t: string): ToolResult => ({ text: t });
  const info = dev.info();
  const offline = "The desk device is not connected right now.";
  if (name === "get_time") { dev.send({ card: "clock" }); return text(localNow(cfg.timezone)); }
  if (name === "get_weather") {
    const { lat, lon } = cfg.home;
    if (typeof lat !== "number" || typeof lon !== "number") return text("The home location isn't set up yet, so there is no weather.");
    try {
      // Open-Meteo defaults: temperature in °C, wind in km/h (https://open-meteo.com/en/docs).
      const u = `https://api.open-meteo.com/v1/forecast?latitude=${lat}&longitude=${lon}&current=temperature_2m,weather_code,wind_speed_10m&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max&temperature_unit=celsius&wind_speed_unit=kmh&timezone=auto&forecast_days=2`;
      const r = await fetch(u, { signal: AbortSignal.timeout(8000) });
      if (!r.ok) throw new Error("open-meteo " + r.status);
      const j = await r.json() as { current: { temperature_2m: number; weather_code: number; wind_speed_10m: number };
                                    daily: { weather_code?: number[]; temperature_2m_max: number[]; temperature_2m_min: number[]; precipitation_probability_max?: number[] } };
      const c = Math.round(j.current.temperature_2m), txt = wxText(j.current.weather_code), wind = Math.round(j.current.wind_speed_10m);
      dev.send({ wx: txt, f: cToF(j.current.temperature_2m), card: "clock" });   // the device's field "f" is °F (wire protocol)
      const d = j.daily, rain = (i: number) => typeof d.precipitation_probability_max?.[i] === "number" ? `, rain chance ${d.precipitation_probability_max[i]} %` : "";
      const tomorrow = typeof d.temperature_2m_max[1] === "number" && typeof d.weather_code?.[1] === "number"
        ? ` Tomorrow: ${wxText(d.weather_code[1])}, high ${Math.round(d.temperature_2m_max[1])} °C, low ${Math.round(d.temperature_2m_min[1])} °C${rain(1)}.` : "";
      return text(`${txt}, ${c} °C now; high ${Math.round(d.temperature_2m_max[0])} °C, low ${Math.round(d.temperature_2m_min[0])} °C${rain(0)}; wind ${wind} km/h.${tomorrow}`);
    } catch { log({ ev: "weather_failed" }); return text("Weather is unavailable right now."); }
  }
  if (name === "notify") {
    const title = String(a.title ?? "").trim(), body = String(a.body ?? "").trim();
    if (!title && !body) return text("Give the notification a title.");
    const n = dev.notify(title || body.slice(0, 40), title ? body : "", asPriority(a.priority));
    return text(dev.online() ? `Shown on the device (${n.priority} priority).` : "The device is offline; it will show the notification when it is back.");
  }
  if (name === "list_notifications") {
    const list = dev.notices(10);
    return text(list.length ? list.map(n => `${new Date(n.at).toISOString()} [${n.priority}${n.seen ? ", seen" : ", new"}] ${n.title}${n.body ? ": " + n.body : ""}`).join("\n") : "No notifications.");
  }
  if (name === "add_note") {
    const t = String(a.text ?? "").trim();
    if (!t) return text("The note is empty.");
    const n = dev.notes.add(t, "agent", new Date(), dev.noteBy?.());
    return text(`Note saved (id ${n.id}).`);
  }
  if (name === "list_notes") {
    const list = dev.notes.list(String(a.query ?? ""), Math.min(50, Math.max(1, Number(a.limit) || 20)));
    return text(list.length ? list.map(n => `${n.id} (${n.created}${n.device ? `, ${n.device}` : ""}): ${n.text.length > 300 ? n.text.slice(0, 300) + "…" : n.text}`).join("\n") : "No notes found.");
  }
  if (name === "read_note") {
    const n = dev.notes.read(String(a.id ?? ""));
    return text(n ? `${n.id} (${n.created}${n.device ? `, ${n.device}${n.room ? `, ${n.room}` : ""}` : ""}):\n${n.text}` : "There is no note with that id.");
  }
  if (name === "personalize") {
    const req: PersonalRequest = {};
    if (typeof a.name === "string" && a.name.trim()) req.name = a.name.trim();
    if (typeof a.eye_color === "string") req.eyeColor = a.eye_color.trim();
    if (typeof a.accent_color === "string") req.accentColor = a.accent_color.trim();
    if (typeof a.speech_rate === "number") req.rate = a.speech_rate;
    if (typeof a.voice === "string" && a.voice.trim()) req.voice = a.voice.trim();
    if (typeof a.engine === "string") req.engine = a.engine.trim().toLowerCase() as Engine;
    return text(dev.personalize(req).message);
  }
  if (SCREEN_TOOL_NAMES.includes(name)) return text(dev.screenTool?.(name, a) ?? "Extra screens are not available here.");
  if (name === "list_devices" && dev.devices && info.household) {
    const list = dev.devices();
    return text(list.map(d => `${d.name}${d.room ? ` (${d.room})` : ""}: ${d.online ? "connected" : "offline"}${d.self ? ", this device" : ""}`).join("\n"));
  }
  if (name === "announce" && dev.announce && info.household) {
    const target = String(a.target ?? "").trim(), msg = String(a.text ?? "").trim().slice(0, 400);
    if (!target || !msg) return text("Give a target (a device name, a room or 'all') and the text.");
    const r = dev.announce(target, msg);
    if (r.unknown) return text("No other device matches that name or room. list_devices has them.");
    if (!r.sent.length && !r.offline.length) return text("That is the device you are talking through; nothing was sent.");
    return text([r.sent.length ? `Sent to ${r.sent.join(", ")}.` : "", r.offline.length ? `Not connected, shown later as a card: ${r.offline.join(", ")}.` : ""].filter(Boolean).join(" "));
  }
  if (!dev.online()) return text(offline);
  if (info.switches && name === "list_matter_switches") return text(dev.matterSwitches().join(", "));
  if (info.switches && name === "set_matter_switch") {
    if (typeof a.name !== "string" || typeof a.on !== "boolean" || Object.keys(a).length !== 2)
      return text("Give an exact Matter switch alias and a boolean on value.");
    const reply = await dev.control({ kind: "matter_switch", name: a.name, on: a.on });
    if (reply.result === "ok") return text(`The Matter accessory accepted the ${a.on ? "on" : "off"} command.`);
    if (reply.result === "invalid") return text("The device rejected the request. Check list_matter_switches.");
    return text("The Matter accessory did not confirm the command. Do not retry automatically or use another tool.");
  }
  const control = await controlDevice(name, a, dev);
  if (control !== null) return text(control);
  if (name === "show_matter_code" && info.matter) {
    dev.send({ matter: { op: "pair" } });
    return text("Asked the device to show the pairing code after this conversation. Scan it in the home app when it appears.");
  }
  if (name === "home_control" && info.home)
    return text(await home(dev, String(a.text ?? "").trim().slice(0, 240), a.language === "de" || a.language === "en" ? a.language : "", log));
  if (name === "look" && info.camera) return look(dev, log);
  return text("Unknown tool.");
}

async function controlDevice(name: string, a: Record<string, unknown>, dev: DeviceLink): Promise<string | null> {
  async function apply(command: Control, confirmation: string) {
    const reply = await dev.control(command);
    switch (reply.result) {
      case "ok": return reply.level === undefined ? confirmation : `Volume is now ${reply.level} of 10.`;
      case "full": return "All eight alarm slots are full. Cancel an alarm first.";
      case "failed": return "The device could not save the change. The previous alarms are unchanged.";
      case "invalid": return "The device rejected the request.";
      case "legacy": return "Request sent. This firmware cannot confirm the change. Do not retry automatically.";
      case "unconfirmed": return "The device did not confirm the change. It may have taken effect. Do not retry automatically.";
    }
  }

  switch (name) {
    case "set_alarm":
    case "cancel_alarm": {
      const asked = String(a.time ?? "").trim();
      if (name === "cancel_alarm" && asked === "all")
        return apply({ kind: "alarm", op: "cancel", time: "all" }, "All alarms cancelled.");
      if (!/^([01]?\d|2[0-3]):[0-5]\d$/.test(asked)) return "Invalid time. Use 24-hour HH:MM.";
      const time = asked.padStart(5, "0");
      if (name === "cancel_alarm") return apply({ kind: "alarm", op: "cancel", time }, `Alarm at ${time} cancelled.`);
      const bytes = Buffer.alloc(40);
      const n = bytes.write(String(a.label ?? "").replace(/[\0\r\n]/g, " "));
      const label = bytes.toString("utf8", 0, n);
      return apply({ kind: "alarm", op: "set", time, label }, `Alarm set for ${time}${label ? ` (${label})` : ""}.`);
    }
    case "list_alarms": {
      const set = dev.alarms().map(al => (al.label ? `${al.time} ${al.label}` : al.time));
      return set.length ? `Alarms: ${set.join(", ")}.` : "No alarms are set.";
    }
    case "set_timer": {
      const minutes = a.minutes ?? 0, seconds = a.seconds ?? 0;
      if (typeof minutes !== "number" || typeof seconds !== "number" || minutes < 0 || seconds < 0)
        return "Give a duration in minutes or seconds.";
      const total = Math.round(60 * minutes + seconds);
      if (!Number.isFinite(total) || total < 1 || total > 86400) return "Timers can run from one second to 24 hours.";
      return apply({ kind: "timer", op: "set", secs: total }, `Timer started for ${sayDuration(total)}.`);
    }
    case "cancel_timer":
      return apply({ kind: "timer", op: "cancel" }, "Timer cancelled.");
    case "check_timer": {
      const remaining = Math.round((dev.timerEnds() - Date.now()) / 1000);
      return remaining > 0 ? `${sayDuration(remaining)} left on the timer.` : "No timer is running.";
    }
    case "set_volume": {
      const op = a.change;
      if (op !== "up" && op !== "down" && op !== "set") return "Choose up, down or set.";
      const level = op === "set" ? a.level : 6;
      if (typeof level !== "number" || !Number.isInteger(level) || level < 1 || level > 10)
        return "Choose a volume level from 1 to 10.";
      return apply({ kind: "volume", op, level }, "Volume changed.");
    }
    default:
      return null;
  }
}

// One picture, handed to the agent as an image. Only while the person is talking to the device (its screen shows a
// camera mark while the picture is taken), so no other client of a shared agent session can take pictures.
async function look(dev: DeviceLink, log: (ev: object) => void): Promise<ToolResult> {
  if (!dev.inTurn()) return { text: "The camera can only be used while someone is talking to the desk device." };
  const t0 = Date.now(), snap = await dev.requestSnap(), ms = Date.now() - t0;
  if (!snap.jpeg) {
    log({ ev: "look_failed", err: snap.err ?? null, ms });
    return { text: snap.err === "timeout" ? "The camera did not answer in time. Say briefly that you couldn't take a picture just now."
      : snap.err === "no camera" ? "There is no camera connected. Say you can't see anything because your camera isn't connected."
      : "Taking the picture failed. Say briefly that you couldn't take a picture just now." };
  }
  log({ ev: "look", bytes: snap.jpeg.byteLength, ms });
  return { image: { data: snap.jpeg, mimeType: "image/jpeg" },
           text: "This is the picture the desk device's camera just took, facing the room. Describe what matters for the question in one or two spoken sentences; do not try to say who people are." };
}

// The device posts the sentence to Home Assistant's conversation API on the LAN and sends back its answer.
async function home(dev: DeviceLink, text: string, lang: string, log: (ev: object) => void): Promise<string> {
  if (!text) return "No request given.";
  const t0 = Date.now(), r = await dev.requestHome(text, lang);
  log({ ev: "home", ok: r.ok === true, type: r.type ?? null, code: r.code ?? null, err: r.err ?? null, ms: Date.now() - t0 });
  if (r.err) return r.err === "not set up"
    ? "The smart home isn't connected to this device. Say that isn't set up yet."
    : r.err === "unauthorized"
    ? "Home Assistant refused the request because the device's access token is wrong or expired. Say briefly that the smart home connection needs to be set up again."
    : "Home Assistant could not be reached. Say briefly that the smart home isn't answering right now.";
  if (r.code === "no_valid_targets")
    return `Home Assistant found no device by that name it is allowed to control${r.speech ? ` (it said: "${r.speech}")` : ""}. Say you couldn't find that device, in one sentence.`;
  if (r.code === "no_intent_match")
    return `Home Assistant did not understand the request${r.speech ? ` (it said: "${r.speech}")` : ""}. Say so briefly, or try once more with a simpler wording.`;
  if (!r.ok) return `Home Assistant could not do it${r.speech ? `: "${r.speech}"` : "."} Tell the person briefly.`;
  return `Home Assistant answered: "${r.speech || "Done."}" Tell the person in a few words, in the language you are speaking.`;
}
