// A stand-in for the Qwen helper (qwend/qwend.py) speaking its protocol: after FAKE_QWEND_READY_MS (default 20) the
// ready frame (id 0, n 0); each sentence comes back as FAKE_QWEND_CHUNKS pieces (default 3) of 2 bytes per character,
// FAKE_QWEND_CHUNK_MS apart (default 10), filled with the piece's number, then the end frame. Speaker "nobody" fails
// (n = -1); the text "crash" exits; "hang" never ends and ignores a cancel; "boom" at start (FAKE_QWEND_BOOM=1) exits
// before ready. {"cancel": id} stops that sentence after the current piece. FAKE_QWEND_LOG gets each job as a line.
import { appendFileSync } from "node:fs";
import { createInterface } from "node:readline";

const env = process.env, sleep = (ms: number) => new Promise(r => setTimeout(r, ms));
const frame = (id: number, n: number, fill = 0) => {
  const b = Buffer.alloc(8 + Math.max(0, n), fill);
  b.writeUInt32LE(id, 0); b.writeInt32LE(n, 4);
  process.stdout.write(b);
};
if (env.FAKE_QWEND_BOOM) process.exit(3);
await sleep(Number(env.FAKE_QWEND_READY_MS ?? 20));
frame(0, 0);

type Job = { id: number; text: string; lang: string; speaker: string; instruct: string };
const jobs: Job[] = [], cancelled = new Set<number>();
const waker: { wake: (() => void) | null } = { wake: null };
void (async () => {
  for await (const line of createInterface({ input: process.stdin })) {
    const m = JSON.parse(line) as Job & { cancel?: number };
    if (m.cancel !== undefined) { cancelled.add(m.cancel); continue; }
    if (env.FAKE_QWEND_LOG) appendFileSync(env.FAKE_QWEND_LOG, line + "\n");
    jobs.push(m); waker.wake?.();
  }
  process.exit(0);
})();
for (;;) {
  if (!jobs.length) await new Promise<void>(r => { waker.wake = r; });
  const j = jobs.shift()!;
  if (j.text === "crash") process.exit(5);
  if (j.speaker === "nobody") { frame(j.id, -1); continue; }
  if (j.text === "hang") { await new Promise(() => {}); }
  const n = Number(env.FAKE_QWEND_CHUNKS ?? 3);
  for (let i = 1; i <= n; i++) {
    await sleep(Number(env.FAKE_QWEND_CHUNK_MS ?? 10));
    if (cancelled.has(j.id)) break;
    frame(j.id, j.text.length * 2, i);
  }
  frame(j.id, 0);
}
