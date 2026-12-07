// The Qwen3-TTS models and the helper's Python environment (qwend/qwend.py). Nothing of it is in the repository:
// scripts/install.sh creates <data dir>/qwen/venv from qwend/requirements.txt (pinned, with hashes) and downloads the
// configured model into <data dir>/qwen/models/<name> from a pinned Hugging Face revision, checking each file's
// SHA-256. Each model directory gets a ".verified" file once every file matched; the relay starts the helper only
// for a verified model and checks the file sizes again at start (a full SHA-256 pass over 2 to 3 GB is left to the
// install script).
//
// The weights are the MLX conversions (8-bit) by mlx-community of Qwen's Qwen3-TTS-12Hz models, Apache-2.0 like the
// originals (https://huggingface.co/Qwen). CustomVoice models have the preset speakers; Base models clone a voice from
// a reference recording (tts.qwen.clone).
import { createHash } from "node:crypto";
import { createWriteStream, existsSync, mkdirSync, readFileSync, renameSync, rmSync, statSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { sha256File } from "./turnmodels.ts";

export type QwenSize = "0.6B" | "1.7B";
export type QwenModel = { repo: string; revision: string; files: [path: string, bytes: number, sha256: string][] };

export const QWEN_MODELS: Record<string, QwenModel> = {
  "0.6B-CustomVoice-8bit": { repo: "mlx-community/Qwen3-TTS-12Hz-0.6B-CustomVoice-8bit", revision: "049ef77fe8816b536193c0c25f9a214d17921282", files: [
    ["config.json", 6058, "2eea3665564268139c3beb8d497fd3c2e4524e9eed5452836cdf1de96ed3cdbd"],
    ["generation_config.json", 245, "f1b90b4513f3b34c62851049e2492d7b4c5940daf1276f89c82b8ef04127f3aa"],
    ["merges.txt", 1671839, "599bab54075088774b1733fde865d5bd747cbcc7a547c5bc12610e874e26f5e3"],
    ["model.safetensors", 1286743170, "3bcb2c4a127e6243e81a30b7126c7865f686d3559de4f938e5d3b150c6a9560d"],
    ["model.safetensors.index.json", 71447, "0c92041960fa189cf35ae538c8d9ca07c468edddd0c9bb52274c5d4d287a860b"],
    ["preprocessor_config.json", 127, "efdde1022ea9d76928bf7a9cd53139138f5ba2e466e837f08f6105ab1af1c119"],
    ["speech_tokenizer/config.json", 2336, "ee65bb901c876664ab8707c487157aa1a6ee57c65969b28fb5ec9dc211e68167"],
    ["speech_tokenizer/configuration.json", 76, "6bc26d64eb5024b4d1dab5a52371958b429256d6c9d59787f1f5294a54e0cebd"],
    ["speech_tokenizer/model.safetensors", 682293092, "836b7b357f5ea43e889936a3709af68dfe3751881acefe4ecf0dbd30ba571258"],
    ["speech_tokenizer/preprocessor_config.json", 234, "fcb3805e597e786d4067706e602f6688524640f8d3396790e2e09b5942fcbdfb"],
    ["tokenizer_config.json", 7344, "dc3c31c3bdaedd5016382bb3cbe07323026775ad51f5a4fb564505992ae4a670"],
    ["vocab.json", 2776833, "ca10d7e9fb3ed18575dd1e277a2579c16d108e32f27439684afa0e10b1440910"],
  ] },
  "1.7B-CustomVoice-8bit": { repo: "mlx-community/Qwen3-TTS-12Hz-1.7B-CustomVoice-8bit", revision: "41d3337e8b7f2843a75841595fc14e4b9a7a4b96", files: [
    ["config.json", 6058, "43f29f9ab55cf387bd2ce1d07e9d95a5ca8974fa2fda4e2b45c13ae64aad3bfa"],
    ["generation_config.json", 245, "f1b90b4513f3b34c62851049e2492d7b4c5940daf1276f89c82b8ef04127f3aa"],
    ["merges.txt", 1671839, "599bab54075088774b1733fde865d5bd747cbcc7a547c5bc12610e874e26f5e3"],
    ["model.safetensors", 2393308931, "b696f4bf45f54497b6de758981e76f1410bd68af05a657477dee466b0202df1a"],
    ["model.safetensors.index.json", 71786, "2551ed02dc288b90cd6b7ec98652433f08ef2ae98fb3eda5248a4b9e5b47d08b"],
    ["preprocessor_config.json", 127, "efdde1022ea9d76928bf7a9cd53139138f5ba2e466e837f08f6105ab1af1c119"],
    ["speech_tokenizer/config.json", 2336, "ee65bb901c876664ab8707c487157aa1a6ee57c65969b28fb5ec9dc211e68167"],
    ["speech_tokenizer/configuration.json", 76, "6bc26d64eb5024b4d1dab5a52371958b429256d6c9d59787f1f5294a54e0cebd"],
    ["speech_tokenizer/model.safetensors", 682293092, "836b7b357f5ea43e889936a3709af68dfe3751881acefe4ecf0dbd30ba571258"],
    ["speech_tokenizer/preprocessor_config.json", 234, "fcb3805e597e786d4067706e602f6688524640f8d3396790e2e09b5942fcbdfb"],
    ["tokenizer_config.json", 7344, "dc3c31c3bdaedd5016382bb3cbe07323026775ad51f5a4fb564505992ae4a670"],
    ["vocab.json", 2776833, "ca10d7e9fb3ed18575dd1e277a2579c16d108e32f27439684afa0e10b1440910"],
  ] },
  "0.6B-Base-8bit": { repo: "mlx-community/Qwen3-TTS-12Hz-0.6B-Base-8bit", revision: "50f45ef0047cde7e84c2ef04326acb8ada2436a7", files: [
    ["config.json", 5522, "b404fb6f99dac6f7a81f3a03af5675b131ecf9936ac75a7c9d75e54044600044"],
    ["generation_config.json", 245, "f1b90b4513f3b34c62851049e2492d7b4c5940daf1276f89c82b8ef04127f3aa"],
    ["merges.txt", 1671839, "599bab54075088774b1733fde865d5bd747cbcc7a547c5bc12610e874e26f5e3"],
    ["model.safetensors", 1304461214, "9488e7005cc0cf44f8804eb543668d0763bb1c649ce6f1eddc663519524b3182"],
    ["model.safetensors.index.json", 77731, "7829f1cc24f5cbd7d7a3ba888bb08c7cf52d82ba79a4f0f3756d41f8bf5e52b4"],
    ["preprocessor_config.json", 127, "efdde1022ea9d76928bf7a9cd53139138f5ba2e466e837f08f6105ab1af1c119"],
    ["speech_tokenizer/config.json", 2336, "ee65bb901c876664ab8707c487157aa1a6ee57c65969b28fb5ec9dc211e68167"],
    ["speech_tokenizer/configuration.json", 76, "6bc26d64eb5024b4d1dab5a52371958b429256d6c9d59787f1f5294a54e0cebd"],
    ["speech_tokenizer/model.safetensors", 682293092, "836b7b357f5ea43e889936a3709af68dfe3751881acefe4ecf0dbd30ba571258"],
    ["speech_tokenizer/preprocessor_config.json", 234, "fcb3805e597e786d4067706e602f6688524640f8d3396790e2e09b5942fcbdfb"],
    ["tokenizer_config.json", 7344, "dc3c31c3bdaedd5016382bb3cbe07323026775ad51f5a4fb564505992ae4a670"],
    ["vocab.json", 2776833, "ca10d7e9fb3ed18575dd1e277a2579c16d108e32f27439684afa0e10b1440910"],
  ] },
  "1.7B-Base-8bit": { repo: "mlx-community/Qwen3-TTS-12Hz-1.7B-Base-8bit", revision: "e7dd0585652209fa0d7783659aad4e8a324de11c", files: [
    ["config.json", 5522, "b14fba6bfd391968876248b843b095696b0188187a3d774a3bddc32544d15627"],
    ["generation_config.json", 245, "f1b90b4513f3b34c62851049e2492d7b4c5940daf1276f89c82b8ef04127f3aa"],
    ["merges.txt", 1671839, "599bab54075088774b1733fde865d5bd747cbcc7a547c5bc12610e874e26f5e3"],
    ["model.safetensors", 2417320525, "b965c581ccf6aa852a4124feeb7a8a111542ee7b213139368b4cc7ba7fd4728b"],
    ["model.safetensors.index.json", 78070, "9592a7c0ac3261a6211978416ef1796d3841225ac0ff0f9d6bfb5d1a6b49e5e9"],
    ["preprocessor_config.json", 127, "efdde1022ea9d76928bf7a9cd53139138f5ba2e466e837f08f6105ab1af1c119"],
    ["speech_tokenizer/config.json", 2336, "ee65bb901c876664ab8707c487157aa1a6ee57c65969b28fb5ec9dc211e68167"],
    ["speech_tokenizer/configuration.json", 76, "6bc26d64eb5024b4d1dab5a52371958b429256d6c9d59787f1f5294a54e0cebd"],
    ["speech_tokenizer/model.safetensors", 682293092, "836b7b357f5ea43e889936a3709af68dfe3751881acefe4ecf0dbd30ba571258"],
    ["speech_tokenizer/preprocessor_config.json", 234, "fcb3805e597e786d4067706e602f6688524640f8d3396790e2e09b5942fcbdfb"],
    ["tokenizer_config.json", 7344, "dc3c31c3bdaedd5016382bb3cbe07323026775ad51f5a4fb564505992ae4a670"],
    ["vocab.json", 2776833, "ca10d7e9fb3ed18575dd1e277a2579c16d108e32f27439684afa0e10b1440910"],
  ] },
};

// The preset speakers of the CustomVoice models (both sizes). None is a native German speaker; the defaults were
// picked by how well Hex understands their German and English (README, Voice).
export const QWEN_SPEAKERS = ["serena", "vivian", "uncle_fu", "ryan", "aiden", "ono_anna", "sohee", "eric", "dylan"];

export const qwenModelName = (size: QwenSize, clone: boolean) => `${size}-${clone ? "Base" : "CustomVoice"}-8bit`;
export const qwenDir = (dataDir: string) => join(dataDir, "qwen");
export const qwenPython = (dataDir: string) => join(qwenDir(dataDir), "venv", "bin", "python");
export const QWEND_SOURCE = resolve(import.meta.dirname, "../qwend/qwend.py");
export const modelBytes = (m: QwenModel) => m.files.reduce((n, f) => n + f[1], 0);

// Whether the model was verified by the install script and every file still has its size.
export function modelReady(dir: string, m: QwenModel): boolean {
  try {
    if (readFileSync(join(dir, ".verified"), "utf8").trim() !== m.revision) return false;
    return m.files.every(([p, bytes]) => statSync(join(dir, p)).size === bytes);
  } catch { return false; }
}

// The helper's command for this configuration, or why there is none.
export function qwenCommand(dataDir: string, size: QwenSize, clone: { audio: string; text: string } | null, intervalMs: number):
  { command: string[]; model: string } | { missing: string } {
  const name = qwenModelName(size, !!clone), dir = join(qwenDir(dataDir), "models", name);
  if (!existsSync(qwenPython(dataDir))) return { missing: "the Qwen runtime is not installed (run scripts/install.sh)" };
  if (!modelReady(dir, QWEN_MODELS[name])) return { missing: `the model ${name} is not downloaded (run scripts/install.sh)` };
  if (clone && !existsSync(clone.audio)) return { missing: "tts.qwen.clone.audio does not exist" };
  const command = [qwenPython(dataDir), "-I", QWEND_SOURCE, "--model", dir, "--interval", String(intervalMs / 1000)];
  if (clone) command.push("--clone-audio", clone.audio, ...(clone.text ? ["--clone-text", clone.text] : []));
  return { command, model: name };
}

type Progress = (line: string) => void;
// Downloads every file of the model that is missing or does not match its SHA-256 into `dir`, then writes .verified.
// Large files stream to disk and report their progress about every 10 %.
export async function downloadQwenModel(dir: string, m: QwenModel, progress: Progress = () => {}, fetchFn: typeof fetch = fetch,
                                        base = "https://huggingface.co"): Promise<void> {
  mkdirSync(dir, { recursive: true, mode: 0o700 });
  rmSync(join(dir, ".verified"), { force: true });
  const total = modelBytes(m);
  let done = 0;
  for (const [path, bytes, sha] of m.files) {
    const file = join(dir, path);
    if (existsSync(file) && statSync(file).size === bytes && await sha256File(file) === sha) { done += bytes; continue; }
    mkdirSync(dirname(file), { recursive: true, mode: 0o700 });
    const res = await fetchFn(`${base}/${m.repo}/resolve/${m.revision}/${path}`, { redirect: "follow", signal: AbortSignal.timeout(3_600_000) });
    if (!res.ok || !res.body) throw new Error(`${path}: HTTP ${res.status}`);
    const h = createHash("sha256"), tmp = file + ".part", out = createWriteStream(tmp, { mode: 0o600 });
    let got = 0, shown = 0;
    try {
      for await (const chunk of res.body as unknown as AsyncIterable<Uint8Array>) {
        h.update(chunk); got += chunk.byteLength;
        if (!out.write(chunk)) await new Promise<void>(r => out.once("drain", () => r()));
        if (bytes > 50e6 && got - shown >= bytes / 10) { shown = got; progress(`${path}: ${Math.round(got / bytes * 100)} % (${Math.round((done + got) / total * 100)} % of the model)`); }
      }
    } finally { await new Promise<void>(r => out.end(() => r())); }
    const digest = h.digest("hex");
    if (got !== bytes || digest !== sha) { rmSync(tmp, { force: true }); throw new Error(`${path}: SHA-256 ${digest} (${got} bytes) does not match the pinned ${sha} (${bytes} bytes)`); }
    renameSync(tmp, file);
    done += bytes;
    if (bytes > 50e6) progress(`${path}: done`);
  }
  writeFileSync(join(dir, ".verified"), m.revision + "\n", { mode: 0o600 });
}
