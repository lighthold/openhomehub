// The second opinion on the wake word (verify.ts): the name in the transcript, compared by sound, failing open.
import { describe, expect, it } from "vitest";
import { heardName, soundKey, unclear, verifyWake } from "../src/verify.ts";
import { FakeStt } from "./fakes.ts";
import { talk } from "./fixtures.ts";

describe("wake-word check", () => {
  it("compares names by sound, not spelling", () => {
    expect(soundKey("Kyra")).toBe(soundKey("Kira"));
    expect(soundKey("Kiera")).toBe(soundKey("Kira"));
    expect(soundKey("Novah")).toBe(soundKey("Nova"));
    expect(soundKey("Jarvis")).toBe(soundKey("Yarvis"));
    expect(soundKey("Phoebe")).toBe(soundKey("Foebe"));
  });
  it("finds the name in a transcript, split or joined, with or without its leading word", () => {
    expect(heardName("Kira.", "Kira")).toBe(true);
    expect(heardName("Kyra, wie spät ist es?", "Kira")).toBe(true);
    expect(heardName("und dann hat sie gesagt Kiera", "Kira")).toBe(true);
    expect(heardName("Okay, Nabu.", "Okay Nabu")).toBe(true);
    expect(heardName("OK Na Boo", "Okay Nabu")).toBe(true);
    expect(heardName("Nabu", "Okay Nabu")).toBe(true);
    expect(heardName("Hey Jarvis", "Hey Jarvis")).toBe(true);
    expect(heardName("Alexander", "Alexa")).toBe(false);
    expect(heardName("Kino", "Kira")).toBe(false);
    expect(heardName("Wie spät ist es?", "Kira")).toBe(false);
    expect(heardName("", "Kira")).toBe(false);
    expect([unclear("Kira."), unclear("Bald mehr, bald weniger.")]).toEqual([true, false]);
  });
  it("refuses only when the engine heard running speech without the name", async () => {
    const stt = new FakeStt();
    stt.text = "Kira";
    expect(await verifyWake(stt, talk(1000), "Kira", 1000)).toMatchObject({ ok: true, why: "heard" });
    stt.text = "Wie spät ist es?";
    expect(await verifyWake(stt, talk(1000), "Kira", 1000)).toMatchObject({ ok: false, why: "not_heard" });
  });
  it("takes a lone word, nothing or another script for unclear, and accepts it", async () => {
    const stt = new FakeStt();
    for (const text of ["Here.", "Cure", "", "كيرا", "…"]) {
      stt.text = text;
      expect(await verifyWake(stt, talk(1000), "Kira", 1000)).toMatchObject({ ok: true, why: "unclear" });
    }
    stt.text = "Here, here!";                                       // two words without the name: running speech
    expect(await verifyWake(stt, talk(1000), "Kira", 1000)).toMatchObject({ ok: false, why: "not_heard" });
  });
  it("fails open: an engine that fails or is too slow accepts", async () => {
    const stt = new FakeStt();
    stt.fail = true;
    expect(await verifyWake(stt, talk(1000), "Kira", 1000)).toMatchObject({ ok: true, why: "failed" });
    stt.fail = false; stt.delayMs = 300; stt.text = "nichts";
    const t0 = Date.now(), v = await verifyWake(stt, talk(1000), "Kira", 50);
    expect(v).toMatchObject({ ok: true, why: "timeout" });
    expect(Date.now() - t0).toBeLessThan(250);
  });
});
