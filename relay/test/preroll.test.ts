// The device's pre-roll (preroll.ts): what the wake message announces and where the command starts.
import { describe, expect, it } from "vitest";
import { commandStart, detectionAt, DETECT_LAG_MS, preRollOf, RISE_LEAD_MS, wakeAudio } from "../src/preroll.ts";

describe("pre-roll", () => {
  it("takes only a sound announcement", () => {
    expect(preRollOf({ pre: 48000, det: 30, rise: 400 })).toEqual({ bytes: 48000, detMs: 30, riseMs: 400 });
    expect(preRollOf({ pre: 48000 })).toEqual({ bytes: 48000, detMs: 0, riseMs: null });
    for (const pre of [undefined, 0, -2, 47999, 1.5, "48000", 4 * 32000 + 2]) expect(preRollOf({ pre })).toBeNull();
    expect(preRollOf({ pre: 48000, det: 5000, rise: -1 })).toEqual({ bytes: 48000, detMs: 0, riseMs: null });   // nonsense is dropped
  });
  it("starts the command RISE_LEAD_MS before the score rose, or DETECT_LAG_MS before the detection", () => {
    const len = 48000;                                              // 1.5 s
    expect(detectionAt(len, { bytes: len, detMs: 40, riseMs: 300 })).toBe(len - 40 * 32);
    expect(commandStart(len, { bytes: len, detMs: 40, riseMs: 300 })).toBe(len - (40 + 300 + RISE_LEAD_MS) * 32);
    expect(commandStart(len, { bytes: len, detMs: 0, riseMs: null })).toBe(len - DETECT_LAG_MS * 32);
    expect(commandStart(len, { bytes: len, detMs: 0, riseMs: 2000 })).toBe(0);     // never before the pre-roll
    expect(wakeAudio(new Uint8Array(len), 40000).length).toBe(1200 * 32);
    expect(wakeAudio(new Uint8Array(len), 10000).length).toBe(10000);
  });
});
