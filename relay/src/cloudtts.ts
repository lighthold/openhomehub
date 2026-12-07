// The optional cloud voices: ElevenLabs and Fish Audio, each with the owner's own API key. Each sentence is one
// streaming HTTP request that returns raw PCM16 at 24 kHz, passed on to the device piece by piece as it arrives:
//   ElevenLabs: POST /v1/text-to-speech/{voice_id}/stream?output_format=pcm_24000
//     (https://elevenlabs.io/docs/api-reference/text-to-speech/stream)
//   Fish Audio: POST /v1/tts with format "pcm", sample_rate 24000, chunked response
//     (https://docs.fish.audio/api-reference/endpoint/openapi-v1/text-to-speech)
// The sentence text goes to the vendor, who bills per character (ElevenLabs) or per UTF-8 byte (Fish Audio).
//
// Keys never live in config.json or the repository: the relay reads them from the environment (ELEVENLABS_API_KEY,
// FISH_API_KEY) or the login keychain (services openhomehub-elevenlabs, openhomehub-fishaudio; the old desk-orb-* items
// are still read), and every error message is
// redacted before it is logged. A failure, a timeout, an exhausted quota or no network makes the sentence fall back to
// Qwen and then macOS (tts.ts), and the engine is skipped for a minute.
import { spawnSync } from "node:child_process";
import type { TtsConfig } from "./config.ts";
import type { OnChunk, SpeakReq, StreamEngine } from "./tts.ts";
import { keychainService, legacyKeychainService } from "./names.ts";
import { RATE_NORMAL } from "./personal.ts";

export type Vendor = "elevenlabs" | "fishaudio";
export const KEYCHAIN_SERVICE: Record<Vendor, string> = { elevenlabs: keychainService("elevenlabs"), fishaudio: keychainService("fishaudio") };
const LEGACY_KEYCHAIN_SERVICE: Record<Vendor, string> = { elevenlabs: legacyKeychainService("elevenlabs"), fishaudio: legacyKeychainService("fishaudio") };
export const KEY_ENV: Record<Vendor, string> = { elevenlabs: "ELEVENLABS_API_KEY", fishaudio: "FISH_API_KEY" };

type Run = typeof spawnSync;
// The vendor's API key: the environment first, then the login keychain (the item's new name, then its old one). Null
// when there is none.
export function readKey(v: Vendor, env: NodeJS.ProcessEnv = process.env, run: Run = spawnSync): { key: string; from: "env" | "keychain" } | null {
  const e = env[KEY_ENV[v]]?.trim();
  if (e) return { key: e, from: "env" };
  for (const service of [KEYCHAIN_SERVICE[v], LEGACY_KEYCHAIN_SERVICE[v]]) {
    const r = run("security", ["find-generic-password", "-s", service, "-w"], { encoding: "utf8", timeout: 5000 });
    const k = r.status === 0 ? String(r.stdout).trim() : "";
    if (k) return { key: k, from: "keychain" };
  }
  return null;
}

// Hides the given secrets and anything that looks like an auth header or a key in a message.
export function redact(s: string, secrets: string[] = []): string {
  let out = s;
  for (const k of secrets) if (k && k.length >= 6) out = out.split(k).join("[redacted]");
  return out.replace(/(xi-api-key|authorization|api[_-]?key)(["']?\s*[:=]\s*["']?)(?:Bearer\s+)?[^\s"',}]+/gi, "$1$2[redacted]")
    .replace(/Bearer\s+[A-Za-z0-9._~+/=-]+/g, "Bearer [redacted]")
    .replace(/\bsk_[A-Za-z0-9]{12,}\b/g, "[redacted]");
}

// A failed request: the HTTP status (0 for no answer) and what kind of failure it was, for the log.
export class CloudError extends Error {
  status: number; kind: "auth" | "quota" | "rate" | "bad_request" | "server" | "network";
  constructor(status: number, detail: string) {
    const kind = status === 0 ? "network" : status === 401 || status === 403 ? "auth" : status === 402 ? "quota"
      : status === 429 ? "rate" : status >= 500 ? "server" : "bad_request";
    super(`${kind}${status ? ` (HTTP ${status})` : ""}${detail ? `: ${detail}` : ""}`);
    this.name = "CloudError"; this.status = status; this.kind = kind;
  }
}

type Request = { url: string; headers: Record<string, string>; body: object };
// One vendor: how to ask for a sentence. The key is read once at start (and again with reload()).
export class CloudEngine implements StreamEngine {
  readonly vendor: Vendor;
  private key: string | null;
  private build: (r: SpeakReq, key: string) => Request;
  private fetchFn: typeof fetch;
  private getKey: () => string | null;
  constructor(vendor: Vendor, build: (r: SpeakReq, key: string) => Request, getKey: () => string | null, fetchFn: typeof fetch = fetch) {
    this.vendor = vendor; this.build = build; this.getKey = getKey; this.fetchFn = fetchFn; this.key = getKey();
  }
  ready() { return !!this.key; }
  reload() { this.key = this.getKey(); return this.ready(); }
  redact = (s: string) => redact(s, this.key ? [this.key] : []);

  async stream(r: SpeakReq, onChunk: OnChunk, onStart: () => void): Promise<void> {
    const key = this.key;
    if (!key) throw new CloudError(401, "no API key");
    const q = this.build(r, key);
    onStart();
    let res: Response;
    try {
      res = await this.fetchFn(q.url, { method: "POST", headers: q.headers, body: JSON.stringify(q.body), signal: r.signal });
    } catch (e) {
      if (r.signal?.aborted) throw r.signal.reason;
      throw new CloudError(0, this.redact((e as Error).message ?? "").slice(0, 80));
    }
    if (!res.ok || !res.body) {
      const detail = await res.text().catch(() => "");
      throw new CloudError(res.status, this.redact(detail.replace(/\s+/g, " ")).slice(0, 120));
    }
    if (/^(?:application\/json|text\/)/.test(res.headers.get("content-type") ?? "")) {
      throw new CloudError(502, "answered with text instead of audio");
    }
    // PCM16 pieces may split a sample; an odd byte waits for the next piece.
    let odd: number | null = null;
    try {
      for await (const raw of res.body as unknown as AsyncIterable<Uint8Array>) {
        let c = raw;
        if (odd !== null) { const j = new Uint8Array(c.byteLength + 1); j[0] = odd; j.set(c, 1); c = j; odd = null; }
        if (c.byteLength % 2) { odd = c[c.byteLength - 1]; c = c.subarray(0, c.byteLength - 1); }
        if (c.byteLength) onChunk(c);
      }
    } catch (e) {
      if (r.signal?.aborted) throw r.signal.reason;
      throw new CloudError(0, "stream broke: " + this.redact((e as Error).message ?? "").slice(0, 60));
    }
  }
  close() {}
}

// The speaking rate (words per minute, 0 = normal) as a speed factor.
const speed = (rate: number, min: number, max: number) => rate ? Math.min(max, Math.max(min, Math.round(rate / RATE_NORMAL * 100) / 100)) : 1;

// ElevenLabs: Flash v2.5 by default (about 75 ms model latency, German and English among 32 languages); language_code
// is sent only to models that take it (not the multilingual v2 models).
export function elevenLabs(c: TtsConfig["elevenlabs"], getKey: () => string | null, fetchFn?: typeof fetch): CloudEngine {
  return new CloudEngine("elevenlabs", (r, key) => ({
    url: `${c.baseUrl}/v1/text-to-speech/${encodeURIComponent(c.voiceId)}/stream?output_format=pcm_24000`,
    headers: { "xi-api-key": key, "content-type": "application/json", accept: "audio/pcm" },
    body: {
      text: r.text, model_id: c.modelId,
      ...(/multilingual_v2/.test(c.modelId) ? {} : { language_code: r.lang }),
      ...(r.rate ? { voice_settings: { speed: speed(r.rate, 0.7, 1.2) } } : {}),
    },
  }), getKey, fetchFn);
}

// Fish Audio: S3 Pro by default; the voice is a reference_id from the Fish Audio library or your own voice model
// (empty: the model's default voice).
export function fishAudio(c: TtsConfig["fishaudio"], getKey: () => string | null, fetchFn?: typeof fetch): CloudEngine {
  return new CloudEngine("fishaudio", (r, key) => ({
    url: `${c.baseUrl}/v1/tts`,
    headers: { authorization: `Bearer ${key}`, "content-type": "application/json", model: c.model },
    body: {
      text: r.text, format: "pcm", sample_rate: 24000, latency: c.latency, language: r.lang,
      ...(c.referenceId ? { reference_id: c.referenceId } : {}),
      ...(r.rate ? { prosody: { speed: speed(r.rate, 0.5, 2) } } : {}),
    },
  }), getKey, fetchFn);
}
