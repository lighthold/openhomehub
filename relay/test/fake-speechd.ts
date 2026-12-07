// A stand-in for the speech helper (speechd/speechd.swift) speaking its frame protocol: each job's text comes back as
// PCM in two frames (2 bytes per character, then 2 more), then the end frame. Voice "Nobody" fails like an unknown
// voice; the text "crash" makes it exit. FAKE_SPEECHD_LOG gets each job as a JSON line. FAKE_SPEECHD_MS makes each job
// take that long, one job after another, like the real helper (one AVSpeechSynthesizer renders one sentence at a time).
import { appendFileSync } from "node:fs";
import { createInterface } from "node:readline";

const frame = (id: number, n: number, fill = 1) => {
  const b = Buffer.alloc(8 + Math.max(0, n), fill);
  b.writeUInt32LE(id, 0); b.writeInt32LE(n, 4);
  process.stdout.write(b);
};
for await (const line of createInterface({ input: process.stdin })) {
  const job = JSON.parse(line) as { id: number; text: string; voice: string; rate: number };
  if (process.env.FAKE_SPEECHD_LOG) appendFileSync(process.env.FAKE_SPEECHD_LOG, line + "\n");
  if (job.text === "crash") process.exit(5);
  if (job.voice === "Nobody") { frame(job.id, -1); continue; }
  if (process.env.FAKE_SPEECHD_MS) await new Promise(r => setTimeout(r, Number(process.env.FAKE_SPEECHD_MS)));
  frame(job.id, job.text.length * 2, 7);
  frame(job.id, 2, 9);
  frame(job.id, 0);
}
