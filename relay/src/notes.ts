// Quick notes: one markdown file per note in notes.dir (default <data dir>/notes), named by the local time it was
// taken and its first words, e.g. 2026-12-07-083012-milch-kaufen.md. "Notiere ..." on the device and the MCP tools
// add_note, list_notes and read_note (tools.ts) use it, so every agent sees the same notes. One notebook for the whole
// household: each note records the device (and its room) that took it. Plain files: open the folder
// in any editor, sync it, or delete what you no longer need. Note text is never logged.
import { existsSync, mkdirSync, readdirSync, readFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";

// device and room: which device of the household took the note (one notebook for the whole household).
export type Note = { id: string; created: string; source: string; text: string; device?: string; room?: string };
export type NoteBy = { device: string; room?: string };
const oneLine = (s: string) => s.replace(/[\r\n]+/g, " ").trim().slice(0, 60);
const ID = /^\d{4}-\d{2}-\d{2}-\d{6}(?:-[a-z0-9-]{1,40})?(?:-\d+)?$/;

// Local wall-clock parts in a time zone: { date: "2026-12-07", time: "08:30:12", offset: "+01:00" }.
export function localParts(d: Date, tz: string): { date: string; time: string; iso: string } {
  const p = Object.fromEntries(new Intl.DateTimeFormat("en-CA", { timeZone: tz, year: "numeric", month: "2-digit", day: "2-digit",
    hour: "2-digit", minute: "2-digit", second: "2-digit", hourCycle: "h23", timeZoneName: "longOffset" }).formatToParts(d).map(x => [x.type, x.value]));
  const off = String(p.timeZoneName ?? "GMT").replace("GMT", "") || "+00:00";
  return { date: `${p.year}-${p.month}-${p.day}`, time: `${p.hour}:${p.minute}:${p.second}`, iso: `${p.year}-${p.month}-${p.day}T${p.hour}:${p.minute}:${p.second}${off}` };
}
export function slug(text: string, max = 32): string {
  const s = text.toLowerCase().replace(/ä/g, "ae").replace(/ö/g, "oe").replace(/ü/g, "ue").replace(/ß/g, "ss")
    .normalize("NFKD").replace(/[^a-z0-9]+/g, "-").replace(/^-+|-+$/g, "");
  return s.slice(0, max).replace(/-+$/, "");
}

export class Notes {
  readonly dir: string;
  private tz: string;
  constructor(dir: string, tz: string) { this.dir = dir; this.tz = tz; }

  add(text: string, source: "voice" | "agent", now = new Date(), by?: NoteBy): Note {
    const body = text.trim().slice(0, 20_000);
    if (!body) throw new Error("empty note");
    mkdirSync(this.dir, { recursive: true, mode: 0o700 });
    const { date, time, iso } = localParts(now, this.tz);
    const base = `${date}-${time.replace(/:/g, "")}${slug(body) ? "-" + slug(body) : ""}`;
    let id = base;
    for (let n = 2; existsSync(join(this.dir, id + ".md")); n++) id = `${base}-${n}`;
    const device = by ? oneLine(by.device) : "", room = by?.room ? oneLine(by.room) : "";
    const meta = `created: ${iso}\nsource: ${source}\n${device ? `device: ${device}\n` : ""}${room ? `room: ${room}\n` : ""}`;
    writeFileSync(join(this.dir, id + ".md"), `---\n${meta}---\n\n${body}\n`, { mode: 0o600, flag: "wx" });
    return { id, created: iso, source, text: body, ...(device ? { device } : {}), ...(room ? { room } : {}) };
  }

  read(id: string): Note | null {
    if (!ID.test(id)) return null;
    let raw: string;
    try { raw = readFileSync(join(this.dir, id + ".md"), "utf8"); } catch { return null; }
    const m = /^---\n([\s\S]*?)\n---\n\n?([\s\S]*)$/.exec(raw);
    const meta = Object.fromEntries((m?.[1] ?? "").split("\n").map(l => l.split(/:\s(.*)/s)).filter(x => x.length > 1).map(x => [x[0], x[1]]));
    return { id, created: meta.created ?? "", source: meta.source ?? "", text: (m ? m[2] : raw).trim(),
             ...(meta.device ? { device: meta.device } : {}), ...(meta.room ? { room: meta.room } : {}) };
  }

  // Newest first. A query keeps the notes whose text contains every word of it (case-insensitive).
  list(query = "", limit = 20): Note[] {
    let files: string[] = [];
    try { files = readdirSync(this.dir).filter(f => f.endsWith(".md")).map(f => f.slice(0, -3)).filter(id => ID.test(id)); } catch { return []; }
    files.sort().reverse();
    const words = query.toLowerCase().split(/\s+/).filter(Boolean);
    const out: Note[] = [];
    for (const id of files) {
      const n = this.read(id);
      if (!n) continue;
      const low = n.text.toLowerCase();
      if (words.every(w => low.includes(w))) out.push(n);
      if (out.length >= limit) break;
    }
    return out;
  }
}
