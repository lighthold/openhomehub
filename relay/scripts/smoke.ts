// End-to-end smoke test on this Mac: the real relay with real Hex, real `opencode acp` and the real voices, driven by a fake
// device that streams a spoken question like the firmware does (20 ms frames, mic on until "thinking").
//   node scripts/smoke.ts ["question" ...]
// The agent is OpenCode (`opencode acp`, src/presets.ts). Questions default to one German and one
// English one. It prints what was heard and answered (this script only; the relay itself never logs either), the
// states the device saw and the timings. Uses a temporary data directory; nothing is installed.
// SMOKE_URL=ws://host:port/ws SMOKE_TOKEN=<device token> drives a relay that is already running (the launchd agent)
// instead; then only the states, the audio length and the relay's own log show what happened.
// SMOKE_TWO=1: two devices (kitchen and kids' room). Each asks its question alone first, then both ask at the same
// moment; compare first_audio_ms of the two runs.
// The voice is Qwen when it is installed in the relay's data directory (scripts/install-qwen.sh; linked into the
// temporary one), else macOS. SMOKE_TTS=macos (or say) picks the macOS voices.
import { spawnSync } from "node:child_process";
import { existsSync, mkdtempSync, readFileSync, rmSync, symlinkSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import WebSocket from "ws";
import { defaults, DEFAULT_DATA_DIR, merge, normalize, resolveAgent, validate, type Config } from "../src/config.ts";
import type { Timings } from "../src/device.ts";
import { wavPcm } from "../src/logic.ts";
import { envVar } from "../src/names.ts";
import { startRelay } from "../src/main.ts";

const questions = process.argv.slice(2).length ? process.argv.slice(2) : ["Wie spät ist es?", "What's the weather like at home today?"];
const dir = mkdtempSync(join(tmpdir(), "openhomehub-smoke-"));
const remote = process.env.SMOKE_URL;
const two = process.env.SMOKE_TWO === "1";
const token = remote ? process.env.SMOKE_TOKEN ?? "" : "smoke-device-token-" + Math.random().toString(36).slice(2);
const token2 = token + "-kids";
const installed = join(envVar("DATA") || DEFAULT_DATA_DIR, "qwen");
if (existsSync(installed)) symlinkSync(installed, join(dir, "qwen"));
const cfg: Config = validate(normalize(merge(defaults(dir), {
  port: 0, host: "127.0.0.1", mcpPort: 18788,
  devices: [{ token, name: "Küche", room: "kitchen" }, ...(two ? [{ token: token2, name: "Kinderzimmer", room: "kids room" }] : [])],
  home: { lat: 52.52, lon: 13.40, place: "Berlin" },      // an example city for the weather tool
  assistantName: "Orb", ownerName: "Sam",
  tts: { engine: process.env.SMOKE_TTS || "qwen" },     // SMOKE_TTS=macos or say: the macOS voices, for comparison
  agent: { ...(process.env.SMOKE_OPTIONS ? { options: JSON.parse(process.env.SMOKE_OPTIONS) } : {}) },
})));
cfg.agent = resolveAgent(cfg.agent);

const heard: Record<string, string> = {}, answer: Record<string, string> = {}, timings: Record<string, Timings> = {};
const sleep = (ms: number) => new Promise(r => setTimeout(r, ms));
const relay = remote ? null : await startRelay(cfg, { transcript: (t, d) => { heard[d] = t; }, answer: (t, d) => { answer[d] = t; }, timings: (t, d) => { timings[d] = t; } });
if (relay) {                                              // Hex and the voices load, as after a real start
  await sleep(4000);
  const mac = (await relay.ttsReady) ? "speechd" : "say";
  if (cfg.tts.engine === "qwen" && relay.qwen) await relay.qwen.start();
  console.log("speech engine:", cfg.tts.engine === "qwen" && relay.qwen?.ready() ? `qwen (${cfg.tts.qwen.model}), macOS fallback ${mac}` : `macos (${mac})`);
}
const wsUrl = remote ?? `ws://127.0.0.1:${relay!.port}/ws`;

function sayWav(text: string, voice: string): Uint8Array {
  const f = join(dir, `q-${Math.random().toString(36).slice(2)}.wav`);
  const r = spawnSync("say", ["-v", voice, "-o", f, "--file-format=WAVE", "--data-format=LEI16@16000", text]);
  if (r.status !== 0) throw new Error("say failed");
  return wavPcm(readFileSync(f)).pcm;
}

async function ask(q: string, tok = token, dev = "kueche") {
  const de = /[äöüß]|\b(wie|ist|es|was|wird)\b/i.test(q);
  const pcm = sayWav(q, de ? "Anna" : "Samantha");
  const ws = new WebSocket(wsUrl, { headers: { authorization: `Bearer ${tok}` } });
  await new Promise((res, rej) => { ws.once("open", res); ws.once("error", rej); });
  ws.send(JSON.stringify({ t: "hello", fw: "0.9", board: "orb", cam: false, matter: false, home: false }));
  const states: string[] = []; let audioBytes = 0, micOn = true;
  const t0 = Date.now();
  const done = new Promise<void>(res => ws.on("message", (d, bin) => {
    if (bin) { audioBytes += (d as Buffer).length; return; }
    const m = JSON.parse(String(d));
    if (m.state) { states.push(`${m.state}@${Date.now() - t0}ms`); if (m.state !== "listening") micOn = false; if (m.state === "idle") res(); }
  }));
  // 300 ms of quiet, the question, then quiet until the relay says "thinking" (the device's mic stays on until then).
  const quiet = new Uint8Array(640);
  const frames = [...Array(15).fill(quiet)];
  for (let o = 0; o < pcm.length; o += 640) { const f = new Uint8Array(640); f.set(pcm.subarray(o, o + 640)); frames.push(f); }
  let sent = 0;
  for (const f of frames) { if (!micOn) break; ws.send(f); sent++; await sleep(20); }
  while (micOn && Date.now() - t0 < 20_000) { ws.send(quiet); await sleep(20); }
  const speechEnd = (frames.length) * 20;
  await Promise.race([done, sleep(120_000)]);
  ws.close();
  console.log(JSON.stringify({ device: dev, question: q, heard: heard[dev], answer: answer[dev], states, speech_end_ms: speechEnd, frames_sent: sent,
                               audio_seconds: +(audioBytes / 48000).toFixed(1), timings: timings[dev] }, null, 1));
  delete heard[dev]; delete answer[dev]; delete timings[dev];
}

try {
  if (!two) for (const q of questions) await ask(q);
  else {
    const [q1, q2 = q1] = questions;
    console.log("--- alone"); await ask(q1, token, "kueche"); await ask(q2, token2, "kinderzimmer");
    console.log("--- both at once"); await Promise.all([ask(q1, token, "kueche"), ask(q2, token2, "kinderzimmer")]);
  }
}
finally {
  await relay?.close();
  rmSync(join(dir, "qwen"), { force: true });               // the link only, never the installed Qwen behind it
  rmSync(dir, { recursive: true, force: true });
}
process.exit(0);
