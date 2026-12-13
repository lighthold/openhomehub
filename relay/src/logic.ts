// Helpers without I/O, in one module so the tests can reach them directly.
import { timingSafeEqual } from "node:crypto";

// Compares two secrets in time that does not depend on their contents; only a length mismatch returns early (after
// a dummy comparison of the same cost).
export function safeEqual(a: string, b: string): boolean {
  if (!a || !b) return false;
  const left = Buffer.from(a), right = Buffer.from(b);
  if (left.length === right.length) return timingSafeEqual(left, right);
  timingSafeEqual(left, left);
  return false;
}

// True when `t` equals any configured device token. Every token is compared, so the timing does not reveal which.
export function deviceTokenOk(tokens: string[], t: string | null | undefined): boolean {
  if (!t) return false;
  return tokens.map(token => safeEqual(token, t)).reduce((any, hit) => any || hit, false);
}

// The token of an "Authorization: Bearer <token>" header, or "".
export function bearer(header: string | undefined): string {
  const match = /^Bearer (.*)$/s.exec(header ?? "");
  return match ? match[1].trim() : "";
}

// WMO weather interpretation codes, as used by Open-Meteo (https://open-meteo.com/en/docs).
export function wxText(code: number): string {
  if (code === 0) return "Clear";
  if (code === 1 || code === 2) return "Partly cloudy";
  if (code === 3) return "Cloudy";
  if (code === 45 || code === 48) return "Fog";
  if (code >= 51 && code <= 57) return "Drizzle";
  if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82)) return "Rain";
  if ((code >= 71 && code <= 77) || code === 85 || code === 86) return "Snow";
  if (code >= 95) return "Storms";
  return "Cloudy";
}
export const cToF = (c: number) => Math.round(c * 9 / 5 + 32);

// Match ota_sig.h: only a running image can be a preview. Nine digits per part fit on the device.
export const RELEASE_VERSION = /^\d{1,9}(\.\d{1,9}){0,3}$/;
const PREVIEW_SUFFIX = /-dev\.[0-9a-f]{7}$/;
export function installedVersion(value: unknown): string | undefined {
  return typeof value === "string" && RELEASE_VERSION.test(value.replace(PREVIEW_SUFFIX, "")) ? value : undefined;
}

export function newer(a: string, b: string): boolean {
  if (typeof a !== "string" || !RELEASE_VERSION.test(a) || !installedVersion(b)) return false;
  const current = b.replace(PREVIEW_SUFFIX, "");
  const mine = a.split(".").map(Number), theirs = current.split(".").map(Number);
  const parts = Math.max(mine.length, theirs.length);
  for (let i = 0; i < parts; i++) {
    const diff = (mine[i] || 0) - (theirs[i] || 0);
    if (diff) return diff > 0;
  }
  return current !== b;
}

// Seconds as spoken English: 750 -> "12 minutes 30 seconds", 3600 -> "1 hour", 0 -> "0 seconds".
export function sayDuration(secs: number): string {
  const units: [number, string][] = [[Math.floor(secs / 3600), "hour"], [Math.floor(secs / 60) % 60, "minute"], [secs % 60, "second"]];
  const words = units.filter(([n]) => n > 0).map(([n, unit]) => `${n} ${unit}${n === 1 ? "" : "s"}`);
  return words.length ? words.join(" ") : "0 seconds";
}

// ---- boards and firmware images ----
// Each board's chip as the ESP image header names it (esp_image_header_t.chip_id, bytes 12-13 LE): ESP32-P4 for the
// orb and the cube, ESP32-S3 for the minis. A device that sends no board in hello (firmware 0.6) is an orb.
export const BOARD_CHIP: Record<string, number> = { orb: 0x0012, cube: 0x0012, "orb-mini": 0x0009, "cube-mini": 0x0009 };
export const DEFAULT_BOARD = "orb";
export function deviceBoard(b: unknown): string {
  return typeof b === "string" && /^[a-z0-9-]{1,16}$/.test(b) ? b : DEFAULT_BOARD;
}
export function imageChip(img: Uint8Array): number { return img.length > 13 ? img[12] | (img[13] << 8) : -1; }
// The board tags ("OPENHOMEHUB-BOARD:<board>;", firmware/openhomehub/ota.cpp) found in an image, deduplicated.
const TAG = new TextEncoder().encode("OPENHOMEHUB-BOARD:");
export function imageBoards(img: Uint8Array): string[] {
  const found = new Set<string>();
  for (let i = img.indexOf(TAG[0]); i >= 0; i = img.indexOf(TAG[0], i + 1)) {
    let j = 0; while (j < TAG.length && img[i + j] === TAG[j]) j++;
    if (j < TAG.length) continue;
    const start = i + TAG.length; let end = start;
    while (end < img.length && end - start <= 16 && img[end] !== 0x3b) end++;   // up to ";"
    if (img[end] === 0x3b) found.add(new TextDecoder().decode(img.subarray(start, end)));
  }
  return [...found];
}
// Why an upload for `board` must be refused, or null when it is a good image.
export function imageProblem(board: string, img: Uint8Array, max: number): string | null {
  if (!(board in BOARD_CHIP)) return `unknown board; one of ${Object.keys(BOARD_CHIP).join(", ")}`;
  if (img.byteLength < 65536 || img.byteLength > max || img[0] !== 0xe9) return "not an ESP32 app image";
  // An image for another board would not boot (wrong chip) or would drive the wrong panel: check both marks.
  if (imageChip(img) !== BOARD_CHIP[board]) return `image is for another chip than the ${board} board`;
  const tags = imageBoards(img);
  if (tags.length !== 1 || tags[0] !== board) return `image board tag ${tags.length ? tags.join(",") : "missing"}, expected ${board} (build with BOARD=${board})`;
  return null;
}

// ---- camera pictures (the "look" tool) ----
// device -> relay binary frame: "SNAP" + request id (uint32 LE) + the JPEG (FF D8 ...). Mic audio is never read as one:
// any frame that starts like this is a picture (a 20 ms mic frame that happened to would just be dropped).
export function snapFrame(b: Uint8Array): { id: number; jpeg: Uint8Array } | null {
  if (b.length < 12 || b[0] !== 0x53 || b[1] !== 0x4e || b[2] !== 0x41 || b[3] !== 0x50 || b[8] !== 0xff || b[9] !== 0xd8) return null;
  return { id: (b[4] | (b[5] << 8) | (b[6] << 16) | (b[7] << 24)) >>> 0, jpeg: b.subarray(8) };
}

// ---- audio ----
// A WAV file (RIFF, PCM16 LE mono) around raw samples: what Hex takes.
export function wav(pcm: Uint8Array, rate: number): Uint8Array {
  const out = new Uint8Array(44 + pcm.byteLength), v = new DataView(out.buffer);
  const s = (o: number, t: string) => { for (let i = 0; i < t.length; i++) out[o + i] = t.charCodeAt(i); };
  s(0, "RIFF"); v.setUint32(4, 36 + pcm.byteLength, true); s(8, "WAVE");
  s(12, "fmt "); v.setUint32(16, 16, true); v.setUint16(20, 1, true); v.setUint16(22, 1, true);
  v.setUint32(24, rate, true); v.setUint32(28, rate * 2, true); v.setUint16(32, 2, true); v.setUint16(34, 16, true);
  s(36, "data"); v.setUint32(40, pcm.byteLength, true);
  out.set(pcm, 44);
  return out;
}
// The samples of a PCM16 mono WAV, walking the chunks (macOS `say` writes an FLLR padding chunk before "data").
export function wavPcm(file: Uint8Array): { rate: number; pcm: Uint8Array } {
  const v = new DataView(file.buffer, file.byteOffset, file.byteLength);
  const tag = (o: number) => String.fromCharCode(file[o], file[o + 1], file[o + 2], file[o + 3]);
  if (file.length < 12 || tag(0) !== "RIFF" || tag(8) !== "WAVE") throw new Error("not a WAV file");
  let rate = 0, fmtOk = false;
  for (let o = 12; o + 8 <= file.length;) {
    const id = tag(o), size = v.getUint32(o + 4, true), body = o + 8;
    if (id === "fmt ") {
      fmtOk = v.getUint16(body, true) === 1 && v.getUint16(body + 2, true) === 1 && v.getUint16(body + 14, true) === 16;
      rate = v.getUint32(body + 4, true);
    } else if (id === "data") {
      if (!fmtOk) throw new Error("WAV is not PCM16 mono");
      return { rate, pcm: file.subarray(body, Math.min(file.length, body + size) & ~1) };
    }
    o = body + size + (size & 1);
  }
  throw new Error("WAV has no data chunk");
}
// RMS level of PCM16 LE samples in dBFS (-100 for silence).
export function levelDb(pcm: Uint8Array): number {
  const n = pcm.byteLength >> 1;
  if (!n) return -100;
  const v = new DataView(pcm.buffer, pcm.byteOffset, n * 2);
  let sum = 0;
  for (let i = 0; i < n; i++) { const x = v.getInt16(i * 2, true); sum += x * x; }
  const rms = Math.sqrt(sum / n) / 32768;
  return rms > 0 ? Math.max(-100, 20 * Math.log10(rms)) : -100;
}
// Levels (dBFS) of consecutive frames of `frame` samples.
export function frameLevels(pcm: Uint8Array, frame = 320): number[] {
  const v = new DataView(pcm.buffer, pcm.byteOffset, pcm.byteLength), out: number[] = [];
  for (let o = 0; o + frame * 2 <= pcm.byteLength; o += frame * 2) {
    let s = 0;
    for (let i = 0; i < frame; i++) { const x = v.getInt16(o + i * 2, true) / 32768; s += x * x; }
    out.push(20 * Math.log10(Math.sqrt(s / frame) + 1e-9));
  }
  return out;
}

// ---- text for speech ----
// German or English, from the words of a text. Ties (and text with no telling words) go to `fallback`.
const DE = new Set("ich du er sie es wir ihr und oder nicht ist sind bin bist war hat habe haben wird werden der die das den dem des ein eine einen einem einer kein keine mit auf für fur von zu zum zur im in an am bei nach aus über uber unter wie was wer wo wann warum heute morgen gestern uhr grad jetzt noch schon auch nur sehr gerne danke bitte ja nein mal dann wenn weil dass aber also hier dort".split(" "));
const EN = new Set("i you he she it we they and or not is are am was were has have had will would the a an of to in on at for with from by about how what who where when why today tomorrow yesterday now still already also only very thanks please yes no then if because that but so here there it's i'm that's don't can't".split(" "));
export function detectLanguage(text: string, fallback: "de" | "en"): "de" | "en" {
  let de = /[äöüß]/i.test(text) ? 2 : 0, en = 0;
  for (const w of text.toLowerCase().replace(/[’`]/g, "'").match(/[a-zäöüß']+/g) ?? []) { if (DE.has(w)) de++; if (EN.has(w)) en++; }
  return de > en ? "de" : en > de ? "en" : fallback;
}
// Splits off the complete sentences at the start of `buf` (ended by . ! ? or a line break followed by space or end),
// returning them and the unfinished rest. Short fragments stay with the next sentence so `say` gets natural phrases.
export function takeSentences(buf: string, final: boolean): { done: string[]; rest: string } {
  const done: string[] = [];
  let start = 0, acc = "";
  const re = /([.!?…]+["')\]]*)(\s+|$)|\n+/g;
  for (let m; (m = re.exec(buf));) {
    if (m.index + m[0].length === buf.length && !final && m[2] === "") break;   // "3." may be "3.5": wait for more
    acc += buf.slice(start, m.index + m[0].length); start = m.index + m[0].length;
    if (acc.trim().length >= 12) { done.push(acc.trim()); acc = ""; }
  }
  let rest = acc + buf.slice(start);
  if (final && rest.trim()) { done.push(rest.trim()); rest = ""; }
  return { done, rest };
}
// Text as it should be spoken: no markdown marks, no URLs, no emoji.
export function speakable(text: string): string {
  return text
    .replace(/```[\s\S]*?```/g, " ")
    .replace(/!?\[([^\]]*)\]\([^)]*\)/g, "$1")
    .replace(/https?:\/\/\S+/g, "")
    .replace(/[*_`#>|~]+/g, "")
    .replace(/^\s*[-•]\s+/gm, "")
    .replace(/\p{Extended_Pictographic}/gu, "")
    .replace(/\s+/g, " ")
    .trim();
}

// ---- text for the screen ----
// The UI fonts hold printable ASCII, Latin-1 and typographic dashes, quotes, the ellipsis and the euro sign
// (tools/make_ui_fonts.sh). Anything else would show as a box: map what has a close form, drop the rest, cut to max.
const SCREEN_OK = /[\x20-\x7e\xa0-\xff\u2013\u2014\u2018-\u201e\u2026\u20ac]/u;
const FOLD: Record<string, string> = { "Ł": "L", "ł": "l", "Đ": "D", "đ": "d", "Œ": "OE", "œ": "oe", "ı": "i", "Ħ": "H", "ħ": "h" };
export function screenText(text: string, max: number): string {
  let s = "";
  for (const ch of text.normalize("NFC").replace(/[\u2192\u21d2]/g, "->").replace(/[\u2022\u00b7]/g, "-").replace(/\s+/g, " ").trim()) {
    if (SCREEN_OK.test(ch)) { s += ch; continue; }
    const base = (FOLD[ch] ?? ch).normalize("NFD").replace(/\p{M}/gu, "");   // letters outside Latin-1: the plain letter
    if (base && [...base].every(c => SCREEN_OK.test(c))) s += base;
  }
  s = s.replace(/\s+/g, " ").trim();
  return [...s].length > max ? [...s].slice(0, max - 1).join("").trimEnd() + "\u2026" : s;
}
// A tool call's title as a short activity line: "openhomehub_get_weather" -> "get weather", URLs shortened to their host.
export function activityText(title: string): string {
  return title.replace(/\bopenhomehub[_-]/gi, "").replace(/https?:\/\/([^/\s]+)\S*/g, "$1").replace(/_/g, " ").trim();
}
// A URL for an approval card: all of it, but when it is longer than max, cut in the middle so the host and the end
// (the last path part and the query) stay. "https://" is left off; "http://" stays.
export function middleUrl(url: string, max: number): string {
  const u = url.replace(/^https:\/\//i, "");
  if ([...u].length <= max) return u;
  const slash = u.indexOf("/", u.startsWith("http://") ? 7 : 0), head = slash < 0 ? u : u.slice(0, slash);
  const tail = [...u].slice(-Math.max(12, max - [...head].length - 1)).join("");
  return `${head}\u2026${tail}`;
}
const URL_RE = /https?:\/\/[^\s"'<>]+/gi;
// What an approval shows and says. The card keeps every URL (middle-cut, see middleUrl) and says "sends data" when a URL
// has a query string or the request is a fetch with a body; the spoken question says only the host, plus "with data".
// req.url: the fetch target from the tool call's input, added when the title names no URL.
export type ApprovalText = { screen: string; spoken: string; data: boolean };
export function approvalText(req: { title: string; kind: string; url?: string; body?: boolean }, lang: "de" | "en", max = 90): ApprovalText {
  let title = req.title.replace(/\bopenhomehub[_-]/gi, "").replace(/_/g, " ").replace(/\s+/g, " ").trim();
  if (req.url && /^https?:\/\/\S+$/i.test(req.url) && !/https?:\/\//i.test(title)) title = `${title || req.kind} ${req.url}`;
  const urls = title.match(URL_RE) ?? [];
  const data = urls.some(u => /\?./.test(u)) || (req.kind === "fetch" && req.body === true);
  const note = data ? (lang === "de" ? " \u2013 sendet Daten" : " \u2013 sends data") : "";
  const room = Math.max(24, max - [...title.replace(URL_RE, "")].length - note.length) / Math.max(1, urls.length);
  const screen = title.replace(URL_RE, u => middleUrl(u, Math.floor(room))) + note;
  const spoken = activityText(title) + (data ? (lang === "de" ? " mit Daten" : " with data") : "");
  return { screen, spoken, data };
}
