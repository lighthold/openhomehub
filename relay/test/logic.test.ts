// Pure helpers (logic.ts) and the voice persona (persona.ts).
import { describe, expect, it } from "vitest";
import { bearer, cToF, detectLanguage, deviceBoard, deviceTokenOk, imageBoards, imageChip, imageProblem, levelDb, newer, safeEqual,
         sayDuration, snapFrame, speakable, takeSentences, wav, wavPcm, wxText } from "../src/logic.ts";
import { persona, turnContext } from "../src/persona.ts";
import { fwImage, JPEG, P4, S3, silence, snapBytes, tone } from "./fixtures.ts";

describe("token checks", () => {
  it("safeEqual matches only identical non-empty strings", () => {
    expect(safeEqual("abc", "abc")).toBe(true);
    expect(safeEqual("abc", "abd")).toBe(false);
    expect(safeEqual("abc", "abcd")).toBe(false);
    expect(safeEqual("", "")).toBe(false);
  });
  it("deviceTokenOk accepts any configured token and nothing else", () => {
    expect(deviceTokenOk(["tok-a", "tok-b"], "tok-a")).toBe(true);
    expect(deviceTokenOk(["tok-a", "tok-b"], "tok-b")).toBe(true);
    expect(deviceTokenOk(["tok-a", "tok-b"], "tok-")).toBe(false);
    expect(deviceTokenOk(["tok-a"], " tok-a")).toBe(false);
    expect(deviceTokenOk(["tok-a"], "")).toBe(false);
    expect(deviceTokenOk(["tok-a"], null)).toBe(false);
    expect(deviceTokenOk([], "tok-a")).toBe(false);
  });
  it("bearer reads only a Bearer header", () => {
    expect(bearer("Bearer abc ")).toBe("abc");
    expect(bearer("Basic abc")).toBe("");
    expect(bearer(undefined)).toBe("");
  });
});

describe("weather, versions, durations", () => {
  it("maps WMO codes, including showers and thunderstorms", () => {
    expect(wxText(0)).toBe("Clear");
    expect(wxText(2)).toBe("Partly cloudy");
    expect(wxText(45)).toBe("Fog");
    expect(wxText(53)).toBe("Drizzle");
    expect(wxText(63)).toBe("Rain");
    expect(wxText(81)).toBe("Rain");
    expect(wxText(73)).toBe("Snow");
    expect(wxText(85)).toBe("Snow");
    expect(wxText(95)).toBe("Storms");
  });
  it("converts Celsius to whole Fahrenheit for the device display", () => {
    expect(cToF(0)).toBe(32);
    expect(cToF(21.4)).toBe(71);
    expect(cToF(-10)).toBe(14);
  });
  it("compares firmware versions numerically", () => {
    expect(newer("0.10", "0.9")).toBe(true);
    expect(newer("0.9", "0.10")).toBe(false);
    expect(newer("1.0", "1")).toBe(false);
  });
  it("replaces installer previews with their release and refuses invalid or older offers", () => {
    expect(newer("0.9", "0.9-dev.96bb1ca")).toBe(true);
    expect(newer("0.9", "0.8")).toBe(true);
    expect(newer("0.9", "0.10-dev.0000000")).toBe(false);
    expect(newer("0.9-dev.abcdef0", "0.8")).toBe(false);
    for (const fw of ["", "0.9-dev.abcdef", "0.9-dev.123456g", "0.9-dev.abcdef01", "4294967296.0", "0..9"])
      expect(newer("1", fw)).toBe(false);
  });
  it("says durations in words", () => {
    expect(sayDuration(750)).toBe("12 minutes 30 seconds");
    expect(sayDuration(3601)).toBe("1 hour 1 second");
    expect(sayDuration(0)).toBe("0 seconds");
  });
});

describe("boards, images and pictures", () => {
  it("reads the board from hello, defaulting to the orb", () => {
    expect(deviceBoard("cube")).toBe("cube");
    expect(deviceBoard("cube-mini")).toBe("cube-mini");
    expect(deviceBoard(undefined)).toBe("orb");
    expect(deviceBoard("Cube; drop")).toBe("orb");
    expect(deviceBoard(7)).toBe("orb");
  });
  it("finds the chip id and the board tag in an image", () => {
    expect(imageChip(fwImage("cube", P4))).toBe(0x12);
    expect(imageChip(fwImage("orb-mini", S3))).toBe(9);
    expect(imageBoards(fwImage("cube"))).toEqual(["cube"]);
    expect(imageBoards(fwImage(null))).toEqual([]);
    const two = fwImage("orb"); two.set(new TextEncoder().encode("OPENHOMEHUB-BOARD:cube;"), 9000);
    expect(imageBoards(two).sort()).toEqual(["cube", "orb"]);
    const open = fwImage(null); open.set(new TextEncoder().encode("OPENHOMEHUB-BOARD:" + "x".repeat(40)), 100);   // no ";"
    expect(imageBoards(open)).toEqual([]);
  });
  it("refuses images for another board or chip", () => {
    const max = 0x600000;
    expect(imageProblem("cube", fwImage("cube"), max)).toBeNull();
    expect(imageProblem("orb-mini", fwImage("orb-mini", S3), max)).toBeNull();
    expect(imageProblem("toaster", fwImage("cube"), max)).toMatch(/unknown board/);
    expect(imageProblem("cube", fwImage("cube", S3), max)).toMatch(/another chip/);
    expect(imageProblem("cube", fwImage("orb"), max)).toMatch(/expected cube/);
    expect(imageProblem("cube", fwImage(null), max)).toMatch(/missing/);
    expect(imageProblem("cube", fwImage(null, P4, 1000), max)).toMatch(/not an ESP32/);
    const bad = fwImage("cube"); bad[0] = 0;
    expect(imageProblem("cube", bad, max)).toMatch(/not an ESP32/);
  });
  it("tells a camera frame from mic audio", () => {
    expect(snapFrame(snapBytes(0xdeadbeef))).toEqual({ id: 0xdeadbeef, jpeg: JPEG });
    expect(snapFrame(new Uint8Array(640))).toBeNull();                       // 20 ms of silence
    const notJpeg = new Uint8Array(snapBytes(1)); notJpeg[8] = 0;
    expect(snapFrame(notJpeg)).toBeNull();
  });
});

describe("audio", () => {
  it("wraps PCM in a WAV and reads it back", () => {
    const pcm = tone(100);
    const f = wav(pcm, 16000);
    expect(new TextDecoder().decode(f.subarray(0, 4))).toBe("RIFF");
    expect(f.length).toBe(44 + pcm.length);
    const back = wavPcm(f);
    expect(back.rate).toBe(16000);
    expect([...back.pcm]).toEqual([...pcm]);
  });
  it("skips extra chunks before data, as macOS say writes them", () => {
    const plain = wav(new Uint8Array([1, 2, 3, 4]), 24000);
    const fllr = new Uint8Array(8 + 12); fllr.set(new TextEncoder().encode("FLLR")); new DataView(fllr.buffer).setUint32(4, 12, true);
    const f = new Uint8Array([...plain.subarray(0, 36), ...fllr, ...plain.subarray(36)]);
    expect(wavPcm(f)).toEqual({ rate: 24000, pcm: new Uint8Array([1, 2, 3, 4]) });
    expect(() => wavPcm(new Uint8Array(20))).toThrow(/not a WAV/);
  });
  it("measures levels in dBFS", () => {
    expect(levelDb(silence(20))).toBe(-100);
    expect(levelDb(tone(20, -20))).toBeCloseTo(-20, 0);
    expect(levelDb(tone(20, -40))).toBeCloseTo(-40, 0);
    expect(levelDb(new Uint8Array(0))).toBe(-100);
  });
});

describe("text for speech", () => {
  it("tells German from English", () => {
    expect(detectLanguage("Wie spät ist es?", "en")).toBe("de");
    expect(detectLanguage("What's the weather like today?", "de")).toBe("en");
    expect(detectLanguage("Schalte das Licht aus", "en")).toBe("de");
    expect(detectLanguage("Okay", "en")).toBe("en");
    expect(detectLanguage("Okay", "de")).toBe("de");
  });
  it("splits finished sentences off and keeps the rest", () => {
    expect(takeSentences("Es ist halb acht. Schö", false)).toEqual({ done: ["Es ist halb acht."], rest: "Schö" });
    expect(takeSentences("Ja. Es regnet heute leicht. ", false)).toEqual({ done: ["Ja. Es regnet heute leicht."], rest: "" });
    expect(takeSentences("Es sind 3.", false)).toEqual({ done: [], rest: "Es sind 3." });      // could be 3.5
    expect(takeSentences("Es sind 3.", true)).toEqual({ done: ["Es sind 3."], rest: "" });
    expect(takeSentences("The first line here\nThe second line", true).done).toEqual(["The first line here", "The second line"]);
  });
  it("strips markdown, links, URLs and emoji", () => {
    expect(speakable("**Klar!** Siehe [die Seite](https://example.com) 🙂")).toBe("Klar! Siehe die Seite");
    expect(speakable("- one\n- two")).toBe("one two");
    expect(speakable("Code: ```rm -rf /``` fertig")).toBe("Code: fertig");
  });
});

describe("persona", () => {
  const w = { assistant: "Orb", owner: "Sam", place: "Springfield", language: "en" as const };
  it("follows the board and what the device has", () => {
    expect(persona(w)).toContain("small orb");
    expect(persona(w, { board: "cube-mini", camera: true })).toContain("small cube");
    expect(persona(w, { camera: true })).toContain("- look:");
    expect(persona(w, { camera: false })).toContain("no camera");
    expect(persona(w, { home: true })).toContain("home_control");
    expect(persona(w, { home: false })).toContain("not connected");
    expect(persona(w, { matter: true })).toContain("show_matter_code");
    expect(persona(w)).not.toContain("show_matter_code");
  });
  it("uses the names from the config and falls back without them", () => {
    expect(persona(w)).toContain("Sam's assistant");
    expect(persona(w)).toContain("at Springfield");
    expect(persona({ ...w, owner: "", place: "" })).toContain("the owner's assistant");
    expect(persona({ ...w, language: "de" })).toContain("use German");
  });
  it("tells the agent to refuse computer work", () => {
    expect(persona(w)).toContain("can't do that from here");
  });
  it("marks voice turns in a shared session", () => {
    expect(turnContext("Monday 09:00", false)).toBe("[Monday 09:00]");
    expect(turnContext("Monday 09:00", true)).toMatch(/^\[OpenHomeHub voice message, Monday 09:00\./);
  });
  it("names the device and its room on every turn, so a request without a room means that room", () => {
    const where = { name: "Küche", room: "kitchen" };
    expect(turnContext("Monday 09:00", false, where)).toBe('[Monday 09:00. From the device "Küche" in the kitchen.]');
    expect(turnContext("Monday 09:00", true, where)).toMatch(/Monday 09:00\. From the device "Küche" in the kitchen\. Answer/);
    const p = persona({ ...w, where }, { home: true, household: true });
    expect(p).toContain('the device "Küche" in the kitchen. Whoever talks to you is in the kitchen.');
    expect(p).toContain('names no room ("turn on the light") means the kitchen');
    expect(p).toContain("announce(target, text)");
    expect(persona(w, { home: true })).not.toMatch(/announce|names no room/);
  });
});
