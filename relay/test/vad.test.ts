// The endpointer (vad.ts): when does a spoken turn end?
import { describe, expect, it } from "vitest";
import { defaults } from "../src/config.ts";
import { Endpointer, type VadEvent } from "../src/vad.ts";
import { frames, silence, tone } from "./fixtures.ts";

const cfg = defaults("/tmp/x").vad;   // 700 ms end silence, 15 s max, 8 s no speech, 200 ms min speech
function run(pcm: Uint8Array, over: Partial<typeof cfg> = {}, frameBytes = 640) {
  const vad = new Endpointer({ ...cfg, ...over });
  const events: [VadEvent, number][] = [];
  let ms = 0;
  for (const f of frames(pcm, frameBytes)) {
    ms += f.length / 32;
    const e = vad.push(f);
    if (e) events.push([e, ms]);
    if (vad.done) break;
  }
  return { vad, events };
}
// Speech-like audio: syllables (240 ms loud) with short dips (60 ms) between them.
function talk(ms: number, db = -20): Uint8Array { const parts: Uint8Array[] = []; for (let t = 0; t < ms; t += 300) parts.push(tone(240, db), tone(60, db - 18)); return cat(...parts).subarray(0, Math.round(ms * 32) & ~1); }
const cat = (...parts: Uint8Array[]) => { const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0)); let o = 0; for (const p of parts) { out.set(p, o); o += p.length; } return out; };

describe("Endpointer", () => {
  it("ends 700 ms after the speech stops", () => {
    const { vad, events } = run(cat(silence(300), tone(1500, -25), silence(2000)));
    expect(events.map(e => e[0])).toEqual(["speech_start", "end"]);
    expect(events[0][1]).toBeGreaterThanOrEqual(300 + 200);
    expect(events[1][1]).toBe(300 + 1500 + 700);
    expect(vad.done).toBe("end");
  });
  it("does not end on a short pause between words", () => {
    const { events } = run(cat(silence(200), tone(600, -25), silence(400), tone(600, -25), silence(1000)));
    expect(events.map(e => e[0])).toEqual(["speech_start", "end"]);
    expect(events[1][1]).toBe(200 + 600 + 400 + 600 + 700);
  });
  it("reports no speech when nobody talks, and ignores clicks shorter than minSpeechMs", () => {
    const { events } = run(cat(silence(500), tone(100, -20), silence(9000)));
    expect(events).toEqual([["no_speech", 8000]]);
  });
  it("cuts a turn that runs past maxTurnSeconds", () => {
    const { events } = run(cat(silence(100), talk(20_000)), { maxTurnSeconds: 3 });
    expect(events.at(-1)).toEqual(["max_length", 3000]);
  });
  it("does not end long speech once the quiet start has left the floor window", () => {
    const { events } = run(cat(silence(200), talk(6000), silence(1000)));
    expect(events.map(e => e[0])).toEqual(["speech_start", "end"]);
    expect(events[1][1]).toBe(200 + 6000 - 60 + 700);                // 700 ms after the last syllable
  });
  it("learns steady background noise above the fixed threshold", () => {
    // A -40 dB hum is louder than the fixed -45 dB threshold. It is not taken for speech, and a talker over it ends cleanly.
    const hum = (ms: number) => tone(ms, -40, 100);
    expect(run(hum(9000)).events).toEqual([["no_speech", 8000]]);
    const { events } = run(cat(hum(3000), talk(1500, -18), hum(3000)));
    expect(events.map(e => e[0])).toEqual(["speech_start", "end"]);
    expect(events[1][1]).toBeLessThanOrEqual(3000 + 1500 + 700 + 60);
  });
  it("handles odd frame sizes the same", () => {
    const pcm = cat(silence(300), tone(1000, -25), silence(1000));
    expect(run(pcm, {}, 333).events.map(e => e[0])).toEqual(run(pcm).events.map(e => e[0]));
  });
});
