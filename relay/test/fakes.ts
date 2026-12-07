// Fakes for the device session and the household: a device's WebSocket, Hex, the agent, the voice and the end-of-turn models.
import { EventEmitter } from "node:events";
import type { Brain, TurnHooks, TurnInput } from "../src/brain.ts";
import type { Transcriber } from "../src/stt.ts";
import type { TurnModel } from "../src/turnmodels.ts";
import type { Synthesizer } from "../src/tts.ts";

export const sleep = (ms: number) => new Promise(r => setTimeout(r, ms));

export class FakeWs extends EventEmitter {
  readyState = 1;
  sent: (object | Uint8Array)[] = [];
  closed: [number, string] | null = null;
  pongs = true;                                                    // answers pings (a live device); false: a dead connection
  ping() { if (this.pongs && this.readyState === 1) setTimeout(() => this.emit("pong"), 2); }
  send(d: string | Uint8Array) { this.sent.push(typeof d === "string" ? JSON.parse(d) : d); }
  close(code: number, reason: string) { this.closed = [code, reason]; this.readyState = 3; }
  json() { return this.sent.filter((m): m is Record<string, any> => !(m instanceof Uint8Array)); }
  states() { return this.json().filter(m => m.state).map(m => m.state as string); }
  audioBytes() { return this.sent.filter((m): m is Uint8Array => m instanceof Uint8Array).reduce((n, b) => n + b.length, 0); }
}
export class FakeStt implements Transcriber {
  text = "Wie spät ist es?"; next: string[] = []; fail = false; delayMs = 5; calls = 0; lastWavBytes = 0;
  async transcribe(wav: Uint8Array, signal?: AbortSignal) {
    this.calls++; this.lastWavBytes = wav.length;
    await sleep(this.delayMs); signal?.throwIfAborted();
    if (this.fail) throw new Error("hex down");
    return this.next.length ? this.next.shift()! : this.text;
  }
  async close() {}
}
export type Script = (input: TurnInput, hooks: TurnHooks, signal: AbortSignal) => Promise<{ stopReason: string }>;
export class FakeBrain implements Brain {
  inputs: TurnInput[] = []; aborted = 0;
  script: Script = async (_i, h) => { h.onText("Es ist halb "); h.onText("acht. Schönen Abend noch!"); return { stopReason: "end_turn" }; };
  turn(input: TurnInput, hooks: TurnHooks, signal: AbortSignal) {
    this.inputs.push(input);
    hooks.onStart?.();
    signal.addEventListener("abort", () => { this.aborted++; });
    return this.script(input, hooks, signal);
  }
  newConversations = 0; fixedSession = false;
  async endConversation() {}
  async newConversation() { this.newConversations++; return !this.fixedSession; }
  async close() {}
}
export class FakeTts implements Synthesizer {
  calls: { text: string; lang: string }[] = []; fail = false; delayMs = 2; started: number[] = []; ended: number[] = [];
  async synth(text: string, lang: "de" | "en") {
    this.calls.push({ text, lang }); this.started.push(Date.now());
    if (this.fail) throw new Error("no voice");
    await sleep(this.delayMs);
    this.ended.push(Date.now());
    return new Uint8Array(4800 * 2);           // 200 ms at 24 kHz
  }
}

// The end-of-turn models (turnmodels.ts TurnModel). state[0] counts this stream's chunks, so `prob` can depend on the
// position in the stream (a warm-up) and a shared model shows whether each stream keeps its own state.
export class FakeTurnModel implements TurnModel {
  vadCalls = 0; turnAudio: number[] = [];
  // Silero's answer for a chunk: by default speech when the chunk is louder than -50 dBFS.
  prob: (chunk: Float32Array, n: number) => number = c => chunkDb(c) > -50 ? 0.9 : 0.02;
  // Smart Turn's answer for the call-th question in this model's life.
  complete: (audio: Float32Array, call: number) => number = () => 0.9;
  failVadAfter = Infinity; failTurn = false; delayMs = 0;
  async vad(input: Float32Array, state: Float32Array) {
    if (this.delayMs) await sleep(this.delayMs);
    if (++this.vadCalls > this.failVadAfter) throw new Error("vad failed");
    const s = new Float32Array(state); s[0] += 1;
    return { prob: this.prob(input.subarray(64), state[0]), state: s };
  }
  async turn(audio: Float32Array) {
    this.turnAudio.push(audio.length);
    if (this.failTurn) throw new Error("turn failed");
    return this.complete(audio, this.turnAudio.length - 1);
  }
}
export const chunkDb = (c: Float32Array) => { let s = 0; for (const v of c) s += v * v; return 10 * Math.log10(s / c.length + 1e-12); };
