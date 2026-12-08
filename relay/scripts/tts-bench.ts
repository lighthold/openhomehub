// The voices on this Mac, measured the way the relay uses them: the macOS speech helper (speechd) against Qwen3-TTS
// (0.6B, and 1.7B with --large) on the same German and English sentences.
//   node scripts/tts-bench.ts [--large] [--rounds 20]
//   node scripts/tts-bench.ts --speakers [sohee,eric] [--rounds 10]       only the speaker ranking
// Per engine: time from sending a sentence to its first audio piece (median and p90), real-time factor (time to make
// the sentence / its length), memory of the helper process (footprint), and Hex's word error rate on the audio as a
// stand-in for listening (lower = clearer pronunciation). --speakers instead ranks every Qwen preset speaker (0.6B) by
// that word error rate. Last, two devices speaking at once: two Qwen helpers against one shared helper.
// Needs the Qwen voice installed (scripts/install-qwen.sh; OPENHOMEHUB_DATA as for the relay), swiftc, and Hex with
// the stt.model of the defaults (cohere_transcribe_2). Uses temporary files only. Prints JSON.
import { execSync, spawnSync } from "node:child_process";
import { mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { defaults, DEFAULT_DATA_DIR } from "../src/config.ts";
import { wav } from "../src/logic.ts";
import { envVar } from "../src/names.ts";
import { QwenHelper } from "../src/qwen.ts";
import { qwenCommand, QWEN_SPEAKERS, type QwenSize } from "../src/qwenmodels.ts";
import { SttPool } from "../src/stt.ts";
import { buildSpeechd, OUT_RATE, SpeechdTts, type Lang } from "../src/tts.ts";

const arg = (k: string) => process.argv.includes(k);
const rounds = Number(process.argv[process.argv.indexOf("--rounds") + 1]) || 20;
const dataDir = resolve(envVar("DATA") || DEFAULT_DATA_DIR);
const tmp = mkdtempSync(join(tmpdir(), "openhomehub-tts-bench-"));
const cfg = defaults(tmp);

// Sentences like the agent's answers, numbers written out (so the word error rate measures pronunciation, not how
// Hex writes numbers).
export const DE = [
  "Morgen wird es bewölkt, mit zwölf Grad am Nachmittag.", "Der Timer läuft noch sieben Minuten.",
  "Ich habe dir eine Notiz gespeichert.", "In Tokio ist es gerade kurz nach elf Uhr abends.",
  "Das Licht im Wohnzimmer ist jetzt aus.", "Dein Wecker klingelt morgen um halb sieben.",
  "Die Besprechung ist gespeichert, mit Zusammenfassung und Aufgaben.", "Heute Abend regnet es, nimm lieber einen Schirm mit.",
  "Die Hauptstadt von Australien ist Canberra, nicht Sydney.", "Ich spiele jetzt ruhige Musik in der Küche.",
  "Der Zug nach Hamburg fährt um Viertel nach acht.", "Für vier Personen brauchst du ungefähr fünfhundert Gramm Nudeln.",
  "Das Wasser kocht bei hundert Grad, auf Meereshöhe.", "Ich erinnere dich in einer Stunde an die Wäsche.",
  "Die Heizung im Kinderzimmer steht auf einundzwanzig Grad.", "Gute Nacht, schlaf gut und träum etwas Schönes.",
  "Die Waschmaschine ist in zehn Minuten fertig.", "Ein Kilometer sind tausend Meter.",
  "Am Wochenende soll es sonnig und warm werden.", "Ich habe die Einkaufsliste um Milch und Brot ergänzt.",
];
export const EN = [
  "Tomorrow will be cloudy, with twelve degrees in the afternoon.", "The timer has seven minutes left.",
  "I saved a note for you.", "In Tokyo it is just past eleven at night.",
  "The living room light is off now.", "Your alarm goes off at half past six tomorrow.",
  "The meeting is saved, with a summary and action items.", "It will rain tonight, so take an umbrella.",
  "The capital of Australia is Canberra, not Sydney.", "I'm playing some quiet music in the kitchen.",
  "The train to Boston leaves at a quarter past eight.", "For four people you need about a pound of pasta.",
  "Water boils at one hundred degrees at sea level.", "I'll remind you about the laundry in an hour.",
  "The heating in the kids' room is set to seventy degrees.", "Good night, sleep well and sweet dreams.",
  "The washing machine will be done in ten minutes.", "A kilometer is a thousand meters.",
  "The weekend should be sunny and warm.", "I added milk and bread to the shopping list.",
];

const sorted = (v: number[]) => [...v].sort((a, b) => a - b);
const pct = (v: number[], p: number) => Math.round(sorted(v)[Math.min(v.length - 1, Math.floor(v.length * p))]);
const med = (v: number[]) => pct(v, 0.5);
const words = (s: string) => s.toLowerCase().normalize("NFC").replace(/[^\p{L}\p{N}\s']/gu, " ").split(/\s+/).filter(Boolean);
// Word error rate: word-level edit distance over the reference length.
export function wer(ref: string, hyp: string): number {
  const r = words(ref), h = words(hyp), d = Array.from({ length: r.length + 1 }, (_, i) => [i, ...Array(h.length).fill(0)]);
  for (let j = 1; j <= h.length; j++) d[0][j] = j;
  for (let i = 1; i <= r.length; i++) for (let j = 1; j <= h.length; j++)
    d[i][j] = Math.min(d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + (r[i - 1] === h[j - 1] ? 0 : 1));
  return d[r.length][h.length] / Math.max(1, r.length);
}
// Memory of a process as macOS counts it (physical footprint, includes GPU buffers), in MB.
function footprintMb(pid: number | undefined): number {
  if (!pid) return 0;
  const out = spawnSync("footprint", ["-p", String(pid), "-f", "bytes"], { encoding: "utf8" }).stdout;
  const m = /Footprint:\s+(\d+)\s*B/i.exec(out) ?? /phys_footprint:\s+(\d+)/i.exec(out);
  return m ? Math.round(Number(m[1]) / 1e6) : Math.round(Number(execSync(`ps -o rss= -p ${pid}`).toString().trim() || 0) / 1024);
}

type Speak = (text: string, lang: Lang) => Promise<{ first: number; total: number; pcm: Uint8Array }>;
const concat = (parts: Uint8Array[]) => { const o = new Uint8Array(parts.reduce((n, p) => n + p.byteLength, 0)); let i = 0; for (const p of parts) { o.set(p, i); i += p.byteLength; } return o; };
function timedSpeak(run: (text: string, lang: Lang, onChunk: (c: Uint8Array) => void) => Promise<unknown>): Speak {
  return async (text, lang) => {
    const parts: Uint8Array[] = [], t0 = performance.now();
    let first = 0;
    await run(text, lang, c => { if (!first) first = performance.now() - t0; parts.push(c); });
    return { first, total: performance.now() - t0, pcm: concat(parts) };
  };
}
const qwenSpeak = (h: QwenHelper, speakers: { de: string; en: string }) =>
  timedSpeak((text, lang, on) => h.stream({ text, lang, speaker: speakers[lang], instruct: "" }, on, () => {}));

const stt = SttPool.hex(cfg.stt, 1);
await stt.start();
const transcribe = (pcm: Uint8Array) => stt.transcribe("bench", wav(pcm, OUT_RATE));

async function measure(speak: Speak, langs: Lang[] = ["de", "en"]) {
  const res: Record<string, unknown> = {};
  for (const lang of langs) {
    const list = (lang === "de" ? DE : EN).slice(0, rounds);
    await speak(list[0], lang);                                   // warm
    const first: number[] = [], rtf: number[] = [], errs: number[] = [], worst: string[] = [];
    for (const s of list) {
      const r = await speak(s, lang);
      first.push(r.first); rtf.push(r.total / (r.pcm.byteLength / 2 / OUT_RATE * 1000));
      const heard = await transcribe(r.pcm), e = wer(s, heard);
      errs.push(e);
      if (e >= 0.25) worst.push(`${s} -> ${heard}`);                // the bench's own sentences, nothing personal
    }
    res[lang] = { sentences: list.length, first_chunk_ms_median: med(first), first_chunk_ms_p90: pct(first, 0.9),
                  rtf_median: Math.round(med(rtf.map(x => x * 1000))) / 1000, wer: Math.round(errs.reduce((a, b) => a + b, 0) / errs.length * 1000) / 1000,
                  ...(worst.length ? { worst } : {}) };
  }
  return res;
}

async function startQwen(size: QwenSize) {
  const c = qwenCommand(dataDir, size, null, cfg.tts.qwen.chunkMs);
  if ("missing" in c) throw new Error(c.missing);
  const h = new QwenHelper(c.command);
  const t0 = Date.now();
  await h.start();
  return { h, load_ms: Date.now() - t0 };
}

const out: Record<string, unknown> = { rounds, machine: execSync("sysctl -n machdep.cpu.brand_string").toString().trim(),
  memory_gb: Math.round(Number(execSync("sysctl -n hw.memsize").toString()) / 2 ** 30) };

// macOS speech helper with the default voices.
const bin = arg("--speakers") ? null : await buildSpeechd(join(tmp, "bin"));
if (bin) {
  const s = new SpeechdTts([bin], () => ({ voices: cfg.tts.voices, rate: 0 }));
  await s.synth(".", "de"); await s.synth(".", "en");
  out.macos = { voices: cfg.tts.voices, ...(await measure(timedSpeak((text, lang, on) => s.run({ text, voice: cfg.tts.voices[lang], rate: 0 }, on)))), footprint_mb: footprintMb(s.pid()) };
  s.close();
}

const sizes: QwenSize[] = arg("--large") ? ["0.6B", "1.7B"] : ["0.6B"];
for (const size of sizes) {
  const { h, load_ms } = await startQwen(size);
  let speakers = cfg.tts.qwen.speaker;
  if (arg("--speakers") && size === "0.6B") {
    const rank: Record<string, Record<string, number>> = { de: {}, en: {} };
    const only = process.argv[process.argv.indexOf("--speakers") + 1];
    for (const sp of only && !only.startsWith("--") ? only.split(",") : QWEN_SPEAKERS) {
      const r = await measure(qwenSpeak(h, { de: sp, en: sp })) as Record<Lang, { wer: number }>;
      rank.de[sp] = r.de.wer; rank.en[sp] = r.en.wer;
    }
    out.speaker_wer_0_6B = rank;
    h.close(); await stt.close();
    console.log(JSON.stringify(out, null, 1));
    process.exit(0);
  }
  out[`qwen_${size}`] = { speakers, load_and_warm_ms: load_ms, ...(await measure(qwenSpeak(h, speakers))), footprint_mb: footprintMb(h.pid()) };

  // Two devices at once: a second helper (one per device) against both on this one.
  if (size === "0.6B") {
    const { h: h2 } = await startQwen(size);
    const two = async (a: QwenHelper, b: QwenHelper) => {
      const first: number[] = [], rtf: number[] = [];
      for (let i = 0; i < Math.min(rounds, 10); i++) {
        const [x, y] = await Promise.all([qwenSpeak(a, speakers)(DE[i], "de"), qwenSpeak(b, speakers)(EN[i], "en")]);
        for (const r of [x, y]) { first.push(r.first); rtf.push(r.total / (r.pcm.byteLength / 2 / OUT_RATE * 1000)); }
      }
      return { first_chunk_ms_median: med(first), first_chunk_ms_p90: pct(first, 0.9), slowest_rtf: Math.round(Math.max(...rtf) * 1000) / 1000 };
    };
    await two(h, h2);                                             // warm both
    out.two_devices_0_6B = { two_helpers: await two(h, h2), one_shared_helper: await two(h, h),
                             footprint_mb_each: [footprintMb(h.pid()), footprintMb(h2.pid())] };
    h2.close();
  }
  h.close();
}
await stt.close();
console.log(JSON.stringify(out, null, 1));
rmSync(tmp, { recursive: true, force: true });
process.exit(0);
