// End-of-speech benchmark: the energy detector (vad.ts) against Silero + Smart Turn (smartturn.ts) on spoken test
// questions made with macOS `say`, German and English, with and without pauses in the middle of the sentence, in a
// quiet room, with fan noise and with a steady mains hum.
//   node scripts/turn-bench.ts [--models <dir>] [--realtime <clips per device>] [--verbose] [--probs]
// Models: <dir>, else <OPENHOMEHUB_DATA or ~/Library/Application Support/openhomehub>/models (scripts/install.sh puts them
// there). Prints Markdown tables: time from the end of speech to the decision (median, p90), how often a pause in the
// middle of a sentence was cut, turns that did not end, CPU time per second of audio, and the decision delay of one
// device alone against two devices streaming in real time at once. --probs prints Smart Turn's answers per pause
// instead; --verbose prints every clip.
import { execFileSync } from "node:child_process";
import { existsSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { defaults } from "../src/config.ts";
import { defaultDataDir, envVar } from "../src/names.ts";
import { SmartEndpointer } from "../src/smartturn.ts";
import { WorkerModels, type TurnModel } from "../src/turnmodels.ts";
import { Endpointer, type Detector, type VadConfig } from "../src/vad.ts";

const args = process.argv.slice(2);
const opt = (k: string) => { const i = args.indexOf(k); return i >= 0 ? args[i + 1] : undefined; };
const MODELS = opt("--models") ?? join(envVar("DATA") || defaultDataDir(), "models");
const REALTIME = Number(opt("--realtime") ?? 6);
const VERBOSE = args.includes("--verbose");
const PROBE_MS = Number(opt("--probe-ms") ?? 200);
const RATE = 16000;

// ---------- test questions ----------
// {N} is a pause of N ms in the middle of the sentence. Each such question is made twice:
//   spliced: the sentence spoken in one go, and silence put in at the start of the next word (the voice's word marks
//            say where), so the words before the pause keep the melody of a sentence that goes on;
//   slnc:    the same pause written as [[slnc N]] for `say`, where the voice ends a phrase before the pause.
const TEXTS: { lang: "de" | "en"; text: string }[] = [
  { lang: "de", text: "Wie spät ist es?" },
  { lang: "de", text: "Stell einen Wecker für sieben Uhr." },
  { lang: "de", text: "Wie wird das Wetter morgen?" },
  { lang: "de", text: "Mach das Licht im Wohnzimmer aus." },
  { lang: "de", text: "Erinnere mich in zehn Minuten an den Tee." },
  { lang: "de", text: "Was ist die Hauptstadt von Australien?" },
  { lang: "de", text: "Stell einen Wecker für {1000} ähm {800} sieben Uhr." },
  { lang: "de", text: "Wie wird das Wetter {900} morgen in Hamburg?" },
  { lang: "de", text: "Schreib auf, dass ich {1200} Milch kaufen muss." },
  { lang: "de", text: "Erinnere mich an {700} ähm {1000} den Zahnarzttermin." },
  { lang: "de", text: "Mach das Licht {1500} im Flur an." },
  { lang: "de", text: "Wie lange brauche ich nach {1000} Bremen?" },
  { lang: "en", text: "What time is it?" },
  { lang: "en", text: "Set an alarm for seven o'clock." },
  { lang: "en", text: "What's the weather like tomorrow?" },
  { lang: "en", text: "Turn off the lights in the living room." },
  { lang: "en", text: "Remind me about the tea in ten minutes." },
  { lang: "en", text: "What is the capital of Australia?" },
  { lang: "en", text: "Set an alarm for {1000} um {800} seven o'clock." },
  { lang: "en", text: "What's the weather {900} tomorrow in Boston?" },
  { lang: "en", text: "Add a note that I need to {1200} buy milk." },
  { lang: "en", text: "Remind me about {700} uh {1000} the dentist appointment." },
  { lang: "en", text: "Turn on the light {1500} in the hallway." },
  { lang: "en", text: "How long does it take to get to {1000} Chicago?" },
];
const VOICES = { de: ["Anna", "Flo"], en: ["Samantha", "Daniel"] };
const SAY_NAME: Record<string, string> = { Flo: "Flo (Deutsch (Deutschland))" };

// A small Swift helper that renders a sentence with AVSpeechSynthesizer at 16 kHz and prints where each word starts.
const MARKS_SWIFT = `
import AVFoundation
let a = CommandLine.arguments   // voice, language prefix, out.raw, text
let voice = AVSpeechSynthesisVoice.speechVoices().first { $0.name == a[1] && $0.language.hasPrefix(a[2]) }!
let synth = AVSpeechSynthesizer(), utt = AVSpeechUtterance(string: a[4]); utt.voice = voice
let fmt = AVAudioFormat(commonFormat: .pcmFormatInt16, sampleRate: 16000, channels: 1, interleaved: true)!
var samples: [Int16] = [], marks: [(Int, Int)] = [], rate = 0.0, finished = false, conv: AVAudioConverter? = nil
synth.write(utt, toBufferCallback: { buf in
  guard let pcm = buf as? AVAudioPCMBuffer else { return }
  if pcm.frameLength == 0 { finished = true; return }
  rate = pcm.format.sampleRate
  if conv == nil { conv = AVAudioConverter(from: pcm.format, to: fmt) }
  let out = AVAudioPCMBuffer(pcmFormat: fmt, frameCapacity: AVAudioFrameCount(Double(pcm.frameLength) * 16000 / rate) + 64)!
  var given = false
  _ = conv!.convert(to: out, error: nil) { _, st in if given { st.pointee = .noDataNow; return nil }; given = true; st.pointee = .haveData; return pcm }
  samples.append(contentsOf: UnsafeBufferPointer(start: out.int16ChannelData![0], count: Int(out.frameLength)))
}, toMarkerCallback: { ms in for m in ms where m.mark == .word { marks.append((m.textRange.location, Int(m.byteSampleOffset))) } })
let until = Date().addingTimeInterval(20)
while !finished && Date() < until { RunLoop.main.run(until: Date().addingTimeInterval(0.05)) }
FileManager.default.createFile(atPath: a[3], contents: samples.withUnsafeBufferPointer { Data(buffer: $0) })
for (c, b) in marks { print(c, Int(Double(b / 4) * 16000 / rate)) }   // float32 samples at the voice's rate -> 16 kHz
`;

type Clip = { name: string; lang: string; kind: "complete" | "spliced" | "slnc"; pcm: Float32Array; speechEnd: number; lastStart: number;
              afterFiller: boolean[] };   // per pause: does it follow a filler word ("ähm", "um", "uh")?
const FILLER = /(?:ähm|um|uh)$/i;
function wavSamples(path: string): Float32Array {
  const b = readFileSync(path), d = b.indexOf("data"), n = b.readUInt32LE(d + 4);
  const pcm = new Int16Array(b.buffer.slice(b.byteOffset + d + 8, b.byteOffset + d + 8 + n));
  return Float32Array.from(pcm, v => v / 32768);
}
// Speech regions of a clean clip in ms: 10 ms frames within 35 dB of the loudest, joined across gaps under 300 ms.
function regions(x: Float32Array): [number, number][] {
  const F = 160, db: number[] = [];
  for (let o = 0; o + F <= x.length; o += F) { let s = 0; for (let i = 0; i < F; i++) s += x[o + i] ** 2; db.push(10 * Math.log10(s / F + 1e-12)); }
  const top = Math.max(...db), out: [number, number][] = [];
  db.forEach((v, i) => {
    if (v < top - 35) return;
    const last = out.at(-1);
    if (last && i * 10 - last[1] < 300) last[1] = i * 10 + 10; else out.push([i * 10, i * 10 + 10]);
  });
  return out;
}
function makeClips(): Clip[] {
  const dir = join(tmpdir(), "openhomehub-turn-bench"); mkdirSync(dir, { recursive: true });
  const marks = join(dir, "marks");
  if (!existsSync(marks)) { writeFileSync(marks + ".swift", MARKS_SWIFT); execFileSync("swiftc", ["-O", marks + ".swift", "-o", marks]); }
  const clips: Clip[] = [];
  TEXTS.forEach((t, i) => VOICES[t.lang].forEach((voice, j) => {
    const name = `${t.lang}-${i}-${j}`;
    // The sentence without the pauses, and where (character index) each pause goes.
    const parts = t.text.split(/\s*\{(\d+)\}\s*/);
    const afterFiller = parts.filter((_, k) => k % 2 === 0).slice(0, -1).map(p => FILLER.test(p.trim()));
    let spoken = parts[0];
    const at: { char: number; ms: number }[] = [];
    for (let k = 1; k < parts.length; k += 2) { spoken += " "; at.push({ char: spoken.length, ms: Number(parts[k]) }); spoken += parts[k + 1]; }
    const raw = join(dir, name + ".raw");
    const out = execFileSync(marks, [voice, t.lang, raw, spoken], { encoding: "utf8" });
    const word = new Map(out.trim().split("\n").map(l => l.split(" ").map(Number) as [number, number]));
    const b = readFileSync(raw), voiced = Float32Array.from(new Int16Array(b.buffer, b.byteOffset, b.length >> 1), v => v / 32768);
    if (!at.length) {
      const r = regions(voiced);
      clips.push({ name, lang: t.lang, kind: "complete", pcm: voiced, speechEnd: r.at(-1)![1], lastStart: 0, afterFiller });
      return;
    }
    // spliced
    const pieces: Float32Array[] = [];
    let from = 0, lastStart = 0, len = 0;
    for (const p of at) {
      const cut = word.get(p.char);
      if (cut === undefined) throw new Error(`${name}: no word mark at character ${p.char}`);
      pieces.push(voiced.subarray(from, cut), new Float32Array(p.ms * 16)); len += cut - from + p.ms * 16; from = cut; lastStart = len / 16;
    }
    pieces.push(voiced.subarray(from)); len += voiced.length - from;
    const spliced = new Float32Array(len); let o = 0; for (const p of pieces) { spliced.set(p, o); o += p.length; }
    clips.push({ name, lang: t.lang, kind: "spliced", pcm: spliced, speechEnd: regions(spliced).at(-1)![1], lastStart, afterFiller });
    // slnc
    const f = join(dir, name + "-slnc.wav");
    if (!existsSync(f)) execFileSync("say", ["-v", SAY_NAME[voice] ?? voice, "-o", f, "--file-format=WAVE", "--data-format=LEI16@16000", t.text.replace(/\{(\d+)\}/g, "[[slnc $1]]")]);
    const pcm = wavSamples(f), r = regions(pcm);
    if (r.length !== at.length + 1) console.error(`note: ${name}-slnc shows ${r.length - 1} long gaps, ${at.length} written`);
    clips.push({ name: name + "-slnc", lang: t.lang, kind: "slnc", pcm, speechEnd: r.at(-1)![1], lastStart: r.at(-1)![0], afterFiller });
  }));
  return clips;
}

// ---------- rooms ----------
let seed = 1;
const rnd = () => { seed = (seed * 1103515245 + 12345) & 0x7fffffff; return seed / 0x7fffffff * 2 - 1; };
const rms = (x: Float32Array) => Math.sqrt(x.reduce((s, v) => s + v * v, 0) / x.length);
const gain = (db: number) => 10 ** (db / 20);
function noise(n: number, kind: "quiet" | "fan" | "hum"): Float32Array {
  const out = new Float32Array(n);
  if (kind === "hum") {                       // 50 Hz mains and its harmonics up to 500 Hz, steady
    for (let i = 0; i < n; i++) { let v = 0; for (let h = 1; h <= 10; h++) v += Math.sin(2 * Math.PI * 50 * h * i / RATE + h) / h; out[i] = v; }
  } else if (kind === "fan") {                // brown-ish noise: integrated white noise
    let y = 0; for (let i = 0; i < n; i++) { y = 0.98 * y + rnd(); out[i] = y; }
  } else for (let i = 0; i < n; i++) out[i] = rnd();
  const level = { quiet: -65, fan: -48, hum: -40 }[kind], g = gain(level) / rms(out);
  for (let i = 0; i < n; i++) out[i] *= g;
  if (kind !== "quiet") { const q = noise(n, "quiet"); for (let i = 0; i < n; i++) out[i] += q[i]; }
  return out;
}
const LEAD_MS = 500, TAIL_MS = 4000, SPEECH_DB = -26;
function scene(c: Clip, room: "quiet" | "fan" | "hum"): Int16Array {
  const lead = LEAD_MS * 16, n = lead + c.pcm.length + TAIL_MS * 16, x = noise(n, room);
  const r = regions(c.pcm), active = c.pcm.filter((_, i) => r.some(([a, b]) => i >= a * 16 && i < b * 16));
  const g = gain(SPEECH_DB) / rms(Float32Array.from(active));
  for (let i = 0; i < c.pcm.length; i++) x[lead + i] += c.pcm[i] * g;
  return Int16Array.from(x, v => Math.max(-32768, Math.min(32767, Math.round(v * 32768))));
}

// ---------- detectors ----------
type Timed = TurnModel & { lastTurnMs: number; turnCalls: number };
function timed(m: TurnModel): Timed {
  const t: Timed = {
    lastTurnMs: 0, turnCalls: 0,
    vad: (i, s) => m.vad(i, s),
    turn: async a => { const t0 = performance.now(); const p = await m.turn(a); t.lastTurnMs = performance.now() - t0; t.turnCalls++; return p; },
  };
  return t;
}
type Run = { ended: string | null; by: string | null; atMs: number; wallMs: number };
async function runOne(make: (cb: () => void) => Detector, pcm: Int16Array, model?: Timed): Promise<Run> {
  let resolveEnd!: () => void;
  const ended = new Promise<void>(r => { resolveEnd = r; });
  const d = make(() => { if (d.done) resolveEnd(); });
  const bytes = new Uint8Array(pcm.buffer, pcm.byteOffset, pcm.byteLength);
  for (let o = 0; o < bytes.length && !d.done; o += 640) { d.push(bytes.slice(o, o + 640)); if (d.engine === "smart" && o % 6400 === 0) await new Promise(r => setImmediate(r)); }
  // The energy detector decides inside push(); the model-based one a little later: wait until it is done or idle.
  if (d.engine === "smart") for (let last = -1, t0 = performance.now(); !d.done && performance.now() - t0 < 3000;) {
    await Promise.race([ended, new Promise(r => setTimeout(r, 150))]);
    if (d.audioMs === last) break;
    last = d.audioMs;
  }
  return { ended: d.done, by: d.by, atMs: d.audioMs, wallMs: d.by === "smart_turn" && model ? model.lastTurnMs : 0 };
}

const pct = (xs: number[], p: number) => { if (!xs.length) return NaN; const s = [...xs].sort((a, b) => a - b); return s[Math.min(s.length - 1, Math.floor(p * (s.length - 1) + 0.5))]; };
const f0 = (x: number) => Number.isFinite(x) ? String(Math.round(x)) : "–";

async function main() {
  const clips = makeClips();
  const models = await WorkerModels.start(MODELS);
  const base = defaults("/tmp/x").vad;
  const variants: { name: string; cfg: VadConfig; smart: boolean }[] = [
    { name: "energy (old: 700 ms silence)", cfg: { ...base, engine: "energy" }, smart: false },
    ...[200, 250, 300].map(ms => ({ name: `Silero + Smart Turn, pause ${ms} ms`, cfg: { ...base, pauseMs: ms }, smart: true })),
  ];
  if (args.includes("--probs")) {
    // Smart Turn's answer PROBE_MS into each pause in the middle of a sentence, and PROBE_MS after the end.
    const said = { filler: [0, 0], word: [0, 0], end: [0, 0] };   // [judged complete, of]
    const count = (k: keyof typeof said, p: number) => { said[k][1]++; if (p >= base.turnThreshold) said[k][0]++; };
    for (const c of clips) {
      const r = regions(c.pcm), at = (ms: number) => models.turn(c.pcm.subarray(0, Math.min(c.pcm.length, (ms + PROBE_MS) * 16)));
      const mid: number[] = [];
      for (const [, e] of r.slice(0, -1)) mid.push(await at(e));
      const end = await at(c.speechEnd);
      if (mid.length === c.afterFiller.length) mid.forEach((p, k) => count(c.afterFiller[k] ? "filler" : "word", p));
      count("end", end);
      if (VERBOSE) console.log(`${c.name.padEnd(14)} ${c.kind.padEnd(8)} mid ${mid.map(p => p.toFixed(2)).join(" ").padEnd(10)} end ${end.toFixed(2)}`);
    }
    console.log(`\n| Smart Turn, ${PROBE_MS} ms into the pause | Judged complete |\n| --- | --- |`);
    console.log(`| Pause in the sentence after a filler word (ähm, um, uh) | ${said.filler[0]} of ${said.filler[1]} |`);
    console.log(`| Pause in the sentence after another word | ${said.word[0]} of ${said.word[1]} |`);
    console.log(`| End of the question | ${said.end[0]} of ${said.end[1]} |`);
    await models.close();
    return;
  }
  const rooms = ["quiet", "fan", "hum"] as const;
  const n = (k: Clip["kind"]) => clips.filter(c => c.kind === k).length;
  console.log(`\n${clips.length} clips: ${n("complete")} complete questions, ${n("spliced")} with spliced pauses, ${n("slnc")} with [[slnc]] pauses; ` +
              `x ${rooms.length} rooms; speech ${SPEECH_DB} dBFS, fan noise -48 dBFS, hum -40 dBFS (50 Hz and harmonics to 500 Hz)\n`);
  console.log("| Detector | Room | End of speech to decision, median | p90 | Complete questions cut | Spliced pauses cut | [[slnc]] pauses cut | Not ended 4 s after speech |");
  console.log("| --- | --- | --- | --- | --- | --- | --- | --- |");
  for (const v of variants) for (const room of rooms) {
    const lat: number[] = [], cut = { complete: 0, spliced: 0, slnc: 0 };
    let hung = 0;
    const tm = timed(models);
    for (const c of clips) {
      const r = await runOne(cb => v.smart ? new SmartEndpointer(v.cfg, tm, cb) : new Endpointer(v.cfg, cb), scene(c, room), tm);
      const end = LEAD_MS + c.speechEnd, lastStart = LEAD_MS + c.lastStart;
      let what: string;
      if (r.ended !== "end") { hung++; what = "not ended"; }
      else if (r.atMs < (c.kind === "complete" ? end - 50 : lastStart)) { cut[c.kind]++; what = "cut"; }
      else { lat.push(r.atMs - end + r.wallMs); what = `${Math.round(r.atMs - end + r.wallMs)} ms`; }
      if (VERBOSE) console.log(`  ${v.name} ${room} ${c.name}: ${what} (${r.by}, at ${Math.round(r.atMs)} ms, speech ${end}..)`);
    }
    console.log(`| ${v.name} | ${room} | ${f0(pct(lat, 0.5))} ms | ${f0(pct(lat, 0.9))} ms | ${cut.complete} of ${n("complete")} | ${cut.spliced} of ${n("spliced")} | ${cut.slnc} of ${n("slnc")} | ${hung} |`);
  }

  // CPU: a device that keeps talking (Silero only, every 32 ms), and one Smart Turn decision (an 8 s window).
  const talkPcm = scene({ ...clips[0], pcm: Float32Array.from({ length: 30 * RATE }, (_, i) => clips[1].pcm[i % clips[1].pcm.length]) }, "quiet");
  const cpuOf = async (f: () => Promise<unknown>) => { const c0 = process.cpuUsage(), t0 = performance.now(); await f(); const c = process.cpuUsage(c0); return { cpu: (c.user + c.system) / 1000, wall: performance.now() - t0 }; };
  const sil = await cpuOf(() => runOne(cb => new SmartEndpointer({ ...base, maxTurnSeconds: 60, pauseMs: 10_000, maxPauseMs: 10_000 }, models, cb), talkPcm));
  const eng = await cpuOf(() => runOne(cb => new Endpointer({ ...base, maxTurnSeconds: 60, endSilenceMs: 60_000 }, cb), talkPcm));
  const eight = Float32Array.from({ length: 8 * RATE }, (_, i) => clips[1].pcm[i % clips[1].pcm.length]);
  const st = await cpuOf(async () => { for (let i = 0; i < 20; i++) await models.turn(eight); });
  const secs = talkPcm.length / RATE;
  console.log(`\n| CPU (process, all threads) | |\n| --- | --- |`);
  console.log(`| Energy detector, listening | ${(eng.cpu / secs).toFixed(2)} ms per s of audio |`);
  console.log(`| Silero (and the energy fallback alongside), listening | ${(sil.cpu / secs).toFixed(2)} ms per s of audio |`);
  console.log(`| One Smart Turn decision (features and model, 8 s window) | ${(st.cpu / 20).toFixed(1)} ms CPU, ${(st.wall / 20).toFixed(1)} ms wall |`);

  // Real time: one device alone, then two devices streaming at once (different clips, 20 ms frames on a timer). The
  // delay is the wall-clock time from feeding the frame that completed the deciding chunk to the decision.
  const rt = async (devices: number) => {
    const delays: number[] = [];
    const pool = clips.filter(c => c.kind !== "slnc");
    await Promise.all(Array.from({ length: devices }, async (_, k) => {
      for (const c of pool.filter((_, i) => i % devices === k).slice(0, REALTIME)) {
        const bytes = new Uint8Array(scene(c, "quiet").buffer), fedAt: number[] = [];
        let decided: number | null = null;
        const d = new SmartEndpointer(base, models, () => { if (d.done) decided = performance.now(); });
        const t0 = performance.now();
        for (let o = 0, i = 0; o < bytes.length && decided === null; o += 640, i++) {
          const due = t0 + i * 20 - performance.now();
          if (due > 0) await new Promise(r => setTimeout(r, due));
          fedAt[i] = performance.now(); d.push(bytes.slice(o, o + 640));
        }
        await new Promise(r => setTimeout(r, 200));
        if (decided !== null && d.done === "end") delays.push(decided - fedAt[Math.ceil(d.audioMs / 20) - 1]);
        else if (VERBOSE) console.log(`  real time ${c.name}: ${d.done} ${d.by}`);
      }
    }));
    return delays;
  };
  const one = await rt(1), two = await rt(2);
  console.log("\n| Real time | Turns | Decision delay, median | p90 | max |\n| --- | --- | --- | --- | --- |");
  for (const [name, d] of [["one device", one], ["two devices at once", two]] as const)
    console.log(`| ${name} | ${d.length} | ${pct(d, 0.5).toFixed(1)} ms | ${pct(d, 0.9).toFixed(1)} ms | ${Math.max(...d).toFixed(1)} ms |`);
  await models.close();
}
await main();
