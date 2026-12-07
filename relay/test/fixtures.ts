// Synthetic test data: firmware images, camera frames and mic audio shaped like the device's.

// An ESP app image: magic E9, the chip id at bytes 12-13 (LE), and the board tag ota.cpp puts in every image.
export const P4 = 0x0012, S3 = 0x0009;
export function fwImage(board: string | null, chip = P4, size = 70_000, fill = 0x5a): Uint8Array {
  const b = new Uint8Array(size).fill(fill);
  b[0] = 0xe9; b[12] = chip & 0xff; b[13] = chip >> 8;
  if (board !== null) b.set(new TextEncoder().encode(`OPENHOMEHUB-BOARD:${board};`), 4096);
  return b;
}
// A JPEG-looking payload and the frame the device sends for it: "SNAP" + id (uint32 LE) + JPEG.
export const JPEG = new Uint8Array([0xff, 0xd8, 0xff, 0xe0, 1, 2, 3, 4, 5, 6, 7, 8, 0xff, 0xd9]);
export function snapBytes(id: number, jpeg = JPEG): Uint8Array {
  const f = new Uint8Array(8 + jpeg.length);
  f.set([0x53, 0x4e, 0x41, 0x50]);
  new DataView(f.buffer).setUint32(4, id, true);
  f.set(jpeg, 8);
  return f;
}
// 16 kHz PCM16 LE: a 220 Hz tone at the given level (dBFS), or silence.
export function tone(ms: number, db = -20, hz = 220, rate = 16000): Uint8Array {
  const n = Math.round(rate * ms / 1000), out = new Uint8Array(n * 2), v = new DataView(out.buffer);
  const amp = Math.pow(10, db / 20) * 32767 * Math.SQRT2;
  for (let i = 0; i < n; i++) v.setInt16(i * 2, Math.max(-32768, Math.min(32767, Math.round(amp * Math.sin(2 * Math.PI * hz * i / rate)))), true);
  return out;
}
export const silence = (ms: number, rate = 16000) => new Uint8Array(Math.round(rate * ms / 1000) * 2);
// Cuts audio into device-sized frames (20 ms = 640 bytes).
export function frames(pcm: Uint8Array, size = 640): Uint8Array[] {
  const out: Uint8Array[] = [];
  for (let o = 0; o < pcm.length; o += size) out.push(pcm.slice(o, o + size));
  return out;
}
// Speech-like audio: 200 ms syllables with 60 ms gaps (a steady tone would become the learned background noise).
export function talk(ms: number, db = -20): Uint8Array {
  const parts: number[] = [];
  for (let t = 0; t < ms; t += 260) parts.push(...tone(200, db), ...silence(60));
  return new Uint8Array(parts);
}
// A well-formed (not verifying) image signature, for tests that only store and offer images.
export const SIG = "ab".repeat(64);
