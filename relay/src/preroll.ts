// The audio a device kept from before its wake word fired (protocol 3), and where the command starts in it. How clearly
// the wake word was heard (arbiter.ts clarity) and the level the end-of-speech detector hears the command at (vad.ts
// vadGain) are measured on it too.
//
// The device keeps the last 1.5 s of its microphone and sends it at the start of a wake-word turn, announced by
// {"t":"wake","bot","pre":<bytes>,"det":<ms>,"rise":<ms>} (firmware relay_client.cpp): the first `pre` bytes of the
// stream are that pre-roll, the detection was `det` ms before its end, and the firing model's own score rose `rise`
// ms before the detection. The detector fires only once the mean of its last few scores reaches the cutoff, well after
// the name ended: measured with the shipped okay_nabu model and 18 macOS voices (63 detections, the command said
// straight after the name or 50 or 150 ms later), the detection came 50-380 ms after the end of the name (median 190),
// so a command said straight after it lost its first syllables. The score itself rises within -140..+110 ms of the
// end (median +20); the command is cut RISE_LEAD_MS before that rise, which put 65 % of the cuts within 80 ms before
// to 30 ms after the true end and 6 % later than that (cutting at the detection: all of them later). Searching for a
// quiet frame near the cut moved more cuts into the command (25 % late) and was dropped. A device that sends no rise
// (esp-sr's WakeNet) is cut DETECT_LAG_MS before the detection.
import { RATE } from "./vad.ts";

export const PRE_MAX_BYTES = 4 * RATE * 2;          // what the relay takes as pre-roll at most (the device sends 1.5 s)
export const RISE_LEAD_MS = 60;
export const DETECT_LAG_MS = 190;
export const WAKE_MS = 1200;                        // the pre-roll before the cut that holds the wake word
const BYTES_PER_MS = RATE * 2 / 1000;

export type PreRoll = { bytes: number; detMs: number; riseMs: number | null };

// The pre-roll a wake message announces, or null (older firmware, a tap, nonsense). Validated here, once.
export function preRollOf(m: { pre?: unknown; det?: unknown; rise?: unknown }): PreRoll | null {
  const int = (v: unknown, max: number) => typeof v === "number" && Number.isInteger(v) && v >= 0 && v <= max ? v : null;
  const bytes = int(m.pre, PRE_MAX_BYTES);
  if (!bytes || bytes % 2) return null;
  return { bytes, detMs: int(m.det, 1000) ?? 0, riseMs: int(m.rise, 2000) };
}

const ms2bytes = (ms: number) => Math.round(ms * BYTES_PER_MS) & ~1;

// Byte offset of the detection in a pre-roll of `len` bytes.
export function detectionAt(len: number, p: PreRoll): number {
  return Math.max(0, len - ms2bytes(p.detMs));
}
// Byte offset in the pre-roll where the command starts (the end of the name).
export function commandStart(len: number, p: PreRoll): number {
  const back = p.riseMs !== null ? p.riseMs + RISE_LEAD_MS : DETECT_LAG_MS;
  return Math.min(len, Math.max(0, detectionAt(len, p) - ms2bytes(back)));
}
// The part of the pre-roll that holds the wake word: WAKE_MS up to the cut.
export function wakeAudio(pcm: Uint8Array, cut: number): Uint8Array {
  return pcm.subarray(Math.max(0, cut - ms2bytes(WAKE_MS)), cut);
}
