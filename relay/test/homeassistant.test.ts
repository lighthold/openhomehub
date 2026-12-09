// Home Assistant asked by the relay (homeassistant.ts): the same request and answers as the firmware's home.cpp.
import { describe, expect, it } from "vitest";
import { askHomeAssistant } from "../src/homeassistant.ts";

const C = { url: "http://192.0.2.10:8123", token: "example-home-assistant-token-0123456789" };
const answer = (status: number, body: unknown) => (async () => new Response(typeof body === "string" ? body : JSON.stringify(body), { status })) as unknown as typeof fetch;

describe("home assistant", () => {
  it("reads the spoken answer, the response type and the error code", async () => {
    expect(await askHomeAssistant(C, "Licht an", "de", answer(200, { response: { response_type: "query_answer", speech: { plain: { speech: "Es ist an" } } } })))
      .toEqual({ ok: true, type: "query_answer", speech: "Es ist an" });
    expect(await askHomeAssistant(C, "x", "en", answer(200, { response: { response_type: "error", speech: { plain: { speech: "No" } }, data: { code: "no_valid_targets" } } })))
      .toEqual({ ok: false, type: "error", speech: "No", code: "no_valid_targets" });
    const long = "ä".repeat(400);
    expect((await askHomeAssistant(C, "x", "", answer(200, { response: { response_type: "action_done", speech: { plain: { speech: long } } } }))).speech).toBe("ä".repeat(300));
  });
  it("says why it failed", async () => {
    expect(await askHomeAssistant(C, "x", "de", answer(401, ""))).toEqual({ err: "unauthorized" });
    expect(await askHomeAssistant(C, "x", "de", answer(500, ""))).toEqual({ err: "http 500" });
    expect(await askHomeAssistant(C, "x", "de", answer(200, "not json"))).toEqual({ err: "bad answer" });
    expect(await askHomeAssistant(C, "x", "de", (async () => { throw new Error("ECONNREFUSED"); }) as unknown as typeof fetch)).toEqual({ err: "unreachable" });
    expect(await askHomeAssistant({ url: "", token: "" }, "x", "de", answer(200, {}))).toEqual({ err: "not set up" });
  });
  it("gives up after its timeout", async () => {
    const slow = ((_u: string, init: RequestInit) => new Promise<Response>((_, rej) => init.signal!.addEventListener("abort", () => rej(new Error("aborted"))))) as unknown as typeof fetch;
    expect(await askHomeAssistant(C, "x", "de", slow, 50)).toEqual({ err: "unreachable" });
  });
});
