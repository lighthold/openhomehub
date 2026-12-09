// Duplicate wakes across devices (arbiter.ts): the same question heard by two devices is answered once, by the one
// that heard the wake word more clearly (or, without a pre-roll, the louder one); two people asking different things at
// the same time are both answered.
import { describe, expect, it } from "vitest";
import { clarity, editDistance, normalize, sameQuestion, WakeArbiter } from "../src/arbiter.ts";
import { sleep } from "./fakes.ts";
import { silence, talk, tone } from "./fixtures.ts";

const cat = (...parts: Uint8Array[]) => { const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0)); let o = 0; for (const p of parts) { out.set(p, o); o += p.length; } return out; };

describe("same question", () => {
  it("normalises case and punctuation and allows a few transcription differences", () => {
    expect(normalize("Wie spät ist es?!")).toBe("wie spät ist es");
    expect(editDistance("kitten", "sitting")).toBe(3);
    expect(sameQuestion("Wie spät ist es?", "wie spät ist es")).toBe(true);
    expect(sameQuestion("Wie wird das Wetter morgen?", "Wie wird das Wetter morgen")).toBe(true);
    expect(sameQuestion("Mach das Licht im Wohnzimmer an.", "Mach das Licht im Wohnzimmer aus.")).toBe(true);   // one word apart: same speaker
    expect(sameQuestion("Wie spät ist es?", "Spiel Musik von den Beatles.")).toBe(false);
    expect(sameQuestion("Wann ist das Essen fertig?", "Wie viel ist sieben mal acht?")).toBe(false);
    expect(sameQuestion("", "")).toBe(false);
  });
});

describe("wake arbiter", () => {
  it("the same question on two devices: the louder one answers, the other is dropped", async () => {
    const logs: object[] = [], arb = new WakeArbiter(1500, e => logs.push(e));
    const kitchen = arb.begin("kitchen", 1000), living = arb.begin("living", 1200);
    arb.ended(kitchen); arb.ended(living);
    const [k, l] = await Promise.all([arb.claim(kitchen, "Wie spät ist es?", -30), arb.claim(living, "wie spät ist es", -22)]);
    expect([k, l]).toEqual([false, true]);
    expect(logs).toEqual([{ ev: "duplicate_wake", dropped: "kitchen", kept: "living", db: -30, kept_db: -22 }]);
  });
  it("two people asking different things at the same time are both answered", async () => {
    const arb = new WakeArbiter(1500);
    const kitchen = arb.begin("kitchen"), kids = arb.begin("kids");
    arb.ended(kitchen); arb.ended(kids);
    const r = await Promise.all([arb.claim(kitchen, "Wann ist das Essen fertig?", -20), arb.claim(kids, "Spiel Musik von den Beatles.", -25)]);
    expect(r).toEqual([true, true]);
  });
  it("turns that started far apart are never compared", async () => {
    const arb = new WakeArbiter(1500);
    const a = arb.begin("kitchen", Date.now() - 2000), b = arb.begin("living", Date.now());
    arb.ended(a); arb.ended(b);
    expect(await Promise.all([arb.claim(a, "Wie spät ist es?", -40), arb.claim(b, "Wie spät ist es?", -10)])).toEqual([true, true]);
  });
  it("a device with its transcript waits for the other's transcription, then decides", async () => {
    const arb = new WakeArbiter(1500);
    const a = arb.begin("kitchen"), b = arb.begin("living");
    arb.ended(a); arb.ended(b);
    let first: boolean | null = null;
    const pa = arb.claim(a, "Wie spät ist es?", -15).then(k => { first = k; return k; });
    await sleep(30);
    expect(first).toBeNull();                                       // the living room is still transcribing
    expect(await arb.claim(b, "Wie spät ist es", -35)).toBe(false);
    expect(await pa).toBe(true);
  });
  it("does not wait long for a device that keeps talking: that is someone else", async () => {
    const arb = new WakeArbiter(1500);
    const a = arb.begin("kitchen"), b = arb.begin("kids");
    arb.ended(a);
    const t0 = Date.now();
    expect(await arb.claim(a, "Wie spät ist es?", -20)).toBe(true);
    expect(Date.now() - t0).toBeLessThan(900);                      // END_SLACK_MS past the end of its own speech
    arb.ended(b);
    expect(await arb.claim(b, "Erzähl mir eine lange Geschichte über Drachen.", -20)).toBe(true);
  });
  it("a duplicate that comes after the first one already won is dropped; a turn that went away is no rival", async () => {
    const arb = new WakeArbiter(1500);
    const a = arb.begin("kitchen"), gone = arb.begin("office"), b = arb.begin("living");
    arb.ended(a); arb.gone(gone);
    arb.ended(b);
    const pa = arb.claim(a, "Wie spät ist es?", -40);
    const pb = arb.claim(b, "Wie spät ist es?", -10);              // louder, but a decision once made stands only after both are in
    expect(await Promise.all([pa, pb])).toEqual([false, true]);
    const late = arb.begin("hall"); arb.ended(late);
    expect(await arb.claim(late, "wie spät ist es", 0)).toBe(false);   // the living room already answers
  });
  it("with pre-rolls the clearer wake word answers, though its question was quieter, and it does not wait for the other", async () => {
    const logs: object[] = [], arb = new WakeArbiter(1500, e => logs.push(e));
    const near = arb.begin("kitchen", 1000, 24.5, "kira"), far = arb.begin("living", 1040, 11.2, "kira");
    arb.ended(near);                                                // the living room still captures
    const t0 = Date.now();
    expect(await arb.claim(near, "Wie spät ist es?", -35)).toBe(true);
    expect(Date.now() - t0).toBeLessThan(100);                      // no END_SLACK_MS wait for a device that cannot win
    arb.ended(far);
    expect(await arb.claim(far, "wie spät ist es", -20)).toBe(false);
    expect(logs).toEqual([{ ev: "duplicate_wake", dropped: "living", kept: "kitchen", db: -20, kept_db: -35, clarity: 11.2, kept_clarity: 24.5 }]);
  });
  it("the less clear device waits for the clearer one's transcript; a different question is answered too", async () => {
    const arb = new WakeArbiter(1500);
    const near = arb.begin("kitchen", 1000, 20, "kira"), far = arb.begin("kids", 1100, 8, "kira");
    arb.ended(near); arb.ended(far);
    let farDone: boolean | null = null;
    const pf = arb.claim(far, "Spiel Musik von den Beatles.", -10).then(k => { farDone = k; return k; });
    await sleep(30);
    expect(farDone).toBeNull();                                     // the clearer device is still transcribing
    expect(await arb.claim(near, "Wann ist das Essen fertig?", -30)).toBe(true);
    expect(await pf).toBe(true);
  });
  it("two bots are never the same question", async () => {
    const arb = new WakeArbiter(1500);
    const a = arb.begin("kitchen", 1000, 20, "kira"), b = arb.begin("living", 1000, 10, "nova");
    arb.ended(a); arb.ended(b);
    expect(await Promise.all([arb.claim(a, "Wie spät ist es?", -20), arb.claim(b, "Wie spät ist es?", -20)])).toEqual([true, true]);
  });
  it("off with windowMs 0", async () => {
    const arb = new WakeArbiter(0);
    const a = arb.begin("kitchen"), b = arb.begin("living");
    expect(await Promise.all([arb.claim(a, "Hallo", -10), arb.claim(b, "Hallo", -20)])).toEqual([true, true]);
  });
});

describe("clarity", () => {
  it("clarity: the wake word above the background, near or far, in quiet or noise", () => {
    const near = clarity(cat(silence(300), talk(800, -15), silence(300)))!;
    const far = clarity(cat(tone(300, -50, 97), talk(800, -35), tone(300, -50, 97)))!;
    expect(near).toBeGreaterThan(far);
    expect(far).toBeGreaterThan(5);
    expect(clarity(silence(100))).toBeNull();
  });
});
