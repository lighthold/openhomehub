// One model in a worker thread (turnmodels.ts starts one for Silero VAD and one for Smart Turn). onnxruntime-node
// runs a model on the thread that calls it and blocks that thread meanwhile, so the relay's own thread, which paces
// speech to every device, never runs a model.
//   workerData: { role: "vad" | "turn", path, threads }
//   request  { id, input, state? }  (vad: 576 samples = 64 of context + a 512-sample chunk, and the 2x1x128 state)
//   request  { id, audio }          (turn: the turn's audio so far; the last 8 s are used)
//   reply    { id, prob, state? } or { id, error }
import { parentPort, workerData } from "node:worker_threads";
import ort from "onnxruntime-node";
import { logMel, N_FRAMES, N_MELS } from "./mel.ts";

type Req = { id: number; input?: Float32Array; state?: Float32Array; audio?: Float32Array };
const { role, path, threads } = workerData as { role: "vad" | "turn"; path: string; threads: number };

const session = await ort.InferenceSession.create(path, {
  intraOpNumThreads: threads, interOpNumThreads: 1, executionMode: "sequential", graphOptimizationLevel: "all",
  extra: { session: { intra_op: { allow_spinning: "0" } } },   // idle threads sleep instead of spinning between runs
});
const SR = new ort.Tensor("int64", BigInt64Array.from([16000n]), []);

async function handle(m: Req): Promise<Record<string, unknown>> {
  if (role === "vad") {
    const out = await session.run({
      input: new ort.Tensor("float32", m.input!, [1, m.input!.length]),
      state: new ort.Tensor("float32", m.state!, [2, 1, 128]),
      sr: SR,
    });
    return { prob: (out.output.data as Float32Array)[0], state: out.stateN.data as Float32Array };
  }
  const features = logMel(m.audio!);
  const out = await session.run({ input_features: new ort.Tensor("float32", features, [1, N_MELS, N_FRAMES]) });
  return { prob: (out.logits.data as Float32Array)[0] };
}

parentPort!.on("message", (m: Req) => {
  handle(m).then(r => parentPort!.postMessage({ id: m.id, ...r }), (e: Error) => parentPort!.postMessage({ id: m.id, error: String(e?.message ?? e) }));
});
parentPort!.postMessage({ ready: true, inputs: session.inputNames });
