// The Qwen model download and checks (qwenmodels.ts) with a fake download server; and the helper's command, which
// exists only for an installed runtime and a verified model.
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, truncateSync, writeFileSync } from "node:fs";
import { createHash } from "node:crypto";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { afterEach, describe, expect, it } from "vitest";
import { downloadQwenModel, modelReady, qwenCommand, qwenModelName, QWEN_MODELS, type QwenModel } from "../src/qwenmodels.ts";

let dirs: string[] = [];
afterEach(() => { for (const d of dirs) rmSync(d, { recursive: true, force: true }); dirs = []; });
const tmp = () => { const d = mkdtempSync(join(tmpdir(), "qwen-models-")); dirs.push(d); return d; };
const sha = (b: Uint8Array) => createHash("sha256").update(b).digest("hex");
const big = new Uint8Array(60_000_001).fill(7), small = new TextEncoder().encode('{"a":1}');
const model: QwenModel = { repo: "example/model", revision: "0123456789abcdef", files: [["config.json", small.length, sha(small)], ["sub/model.safetensors", big.length, sha(big)]] };
// Serves the files in pieces; `wrong` serves other bytes for that path.
const fakeFetch = (seen: string[], wrong = "") => (async (url: string) => {
  seen.push(url);
  const path = url.split("/resolve/0123456789abcdef/")[1];
  const body = path === "config.json" ? small : big;
  const out = path === wrong ? new Uint8Array(body.length) : body;
  return new Response(new ReadableStream({ start(c) { for (let i = 0; i < out.length; i += 8_000_000) c.enqueue(out.subarray(i, i + 8_000_000)); c.close(); } }), { status: 200 });
}) as unknown as typeof fetch;

describe("qwen models", () => {
  it("downloads from the pinned revision, checks every SHA-256, reports progress and marks the model verified", async () => {
    const dir = join(tmp(), "m"), seen: string[] = [], lines: string[] = [];
    await downloadQwenModel(dir, model, l => lines.push(l), fakeFetch(seen));
    expect(seen).toEqual(["https://huggingface.co/example/model/resolve/0123456789abcdef/config.json", "https://huggingface.co/example/model/resolve/0123456789abcdef/sub/model.safetensors"]);
    expect(readFileSync(join(dir, ".verified"), "utf8").trim()).toBe(model.revision);
    expect(modelReady(dir, model)).toBe(true);
    expect(lines.some(l => /sub\/model.safetensors: \d+ %/.test(l))).toBe(true);
    seen.length = 0;
    await downloadQwenModel(dir, model, () => {}, fakeFetch(seen));    // a second run downloads nothing
    expect(seen).toEqual([]);
    writeFileSync(join(dir, "config.json"), "{}");                    // a changed file: not ready, downloaded again
    expect(modelReady(dir, model)).toBe(false);
    await downloadQwenModel(dir, model, () => {}, fakeFetch(seen));
    expect(seen).toHaveLength(1);
  });
  it("refuses a file that does not match and leaves no partial file or verified mark", async () => {
    const dir = join(tmp(), "m");
    await expect(downloadQwenModel(dir, model, () => {}, fakeFetch([], "sub/model.safetensors"))).rejects.toThrow(/does not match the pinned/);
    expect(existsSync(join(dir, "sub/model.safetensors.part"))).toBe(false);
    expect(existsSync(join(dir, ".verified"))).toBe(false);
    expect(modelReady(dir, model)).toBe(false);
  });
  it("pins every model by revision, with a SHA-256 for each file", () => {
    for (const name of ["0.6B-CustomVoice-8bit", "1.7B-CustomVoice-8bit", "0.6B-Base-8bit", "1.7B-Base-8bit"]) {
      const m = QWEN_MODELS[name];
      expect(m.revision).toMatch(/^[0-9a-f]{40}$/);
      expect(m.files.length).toBeGreaterThan(8);
      for (const [, bytes, h] of m.files) { expect(bytes).toBeGreaterThan(0); expect(h).toMatch(/^[0-9a-f]{64}$/); }
    }
    expect(qwenModelName("0.6B", false)).toBe("0.6B-CustomVoice-8bit");
    expect(qwenModelName("1.7B", true)).toBe("1.7B-Base-8bit");
  });
  it("the helper runs only with the runtime installed and the model verified", () => {
    const data = tmp();
    expect(qwenCommand(data, "0.6B", null, 320)).toEqual({ missing: "the Qwen runtime is not installed (run scripts/install.sh)" });
    mkdirSync(join(data, "qwen/venv/bin"), { recursive: true }); writeFileSync(join(data, "qwen/venv/bin/python"), "");
    expect(qwenCommand(data, "0.6B", null, 320)).toEqual({ missing: "the model 0.6B-CustomVoice-8bit is not downloaded (run scripts/install.sh)" });
    const m = QWEN_MODELS["0.6B-CustomVoice-8bit"], dir = join(data, "qwen/models/0.6B-CustomVoice-8bit");
    for (const [p, bytes] of m.files) {                               // sparse files of the right size
      mkdirSync(join(dir, p, ".."), { recursive: true }); writeFileSync(join(dir, p), ""); truncateSync(join(dir, p), bytes); }
    writeFileSync(join(dir, ".verified"), m.revision + "\n");
    const c = qwenCommand(data, "0.6B", null, 320);
    expect(c).toMatchObject({ model: "0.6B-CustomVoice-8bit" });
    expect("command" in c && c.command.slice(1)).toEqual(["-I", expect.stringMatching(/qwend\/qwend\.py$/), "--model", dir, "--interval", "0.32"]);
    expect(qwenCommand(data, "0.6B", { audio: join(data, "none.wav"), text: "" }, 320)).toMatchObject({ missing: expect.stringMatching(/0.6B-Base-8bit is not downloaded/) });
  });
});
