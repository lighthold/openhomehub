// Whisper log-mel features for Smart Turn (mel.ts) against Hugging Face's WhisperFeatureExtractor.
// test/mel-reference.json holds 8 frames x 80 bands of the Python extractor's output for two signals: "short" (1.5 s
// of two tones and 0.5 s of silence, so 6 s of front padding) and "long" (8.75 s of tones and 0.25 s of silence, cut
// to the last 8 s).
import { readFileSync } from "node:fs";
import { describe, expect, it } from "vitest";
import { logMel, N_FRAMES, N_MELS } from "../src/mel.ts";

const ref = JSON.parse(readFileSync(new URL("./mel-reference.json", import.meta.url), "utf8")) as { frames: number[]; short: number[][]; long: number[][] };
function signal(tone: number, quiet: number): Float32Array {
  const x = new Float32Array(tone + quiet);
  for (let i = 0; i < tone; i++) x[i] = 0.3 * Math.sin(2 * Math.PI * 220 * i / 16000) + 0.1 * Math.sin(2 * Math.PI * 1375 * i / 16000 + 0.5);
  return x;
}

describe("logMel", () => {
  for (const [name, tone, quiet] of [["short", 24000, 8000], ["long", 140000, 4000]] as const) {
    it(`matches the reference extractor (${name})`, () => {
      const f = logMel(signal(tone, quiet));
      expect(f.length).toBe(N_MELS * N_FRAMES);
      let worst = 0;
      ref.frames.forEach((t, k) => { for (let m = 0; m < N_MELS; m++) worst = Math.max(worst, Math.abs(f[m * N_FRAMES + t] - ref[name][k][m])); });
      expect(worst).toBeLessThan(1e-4);
    });
  }
  it("pads silence to the same features as no audio at the front", () => {
    const x = signal(16000, 0), padded = new Float32Array(48000); padded.set(x, 32000);
    expect(Array.from(logMel(padded))).toEqual(Array.from(logMel(x)));
  });
});
