// Personal settings: the assistant's name, the device's eye and accent colours and the voice (the engine, the macOS
// voice and the Qwen speaker per language, the speaking rate). config.json gives the starting values (assistantName,
// look.*, tts.engine, tts.voices, tts.qwen.speaker, tts.rate);
// changes made by voice ("nenne dich Nova", "sprich langsamer") or through the MCP tool personalize are kept in
// state.json under "personal" and win over config.json. Delete that entry to go back to config.json.
import type { Config } from "./config.ts";
import type { Store } from "./store.ts";
import type { Engine } from "./tts.ts";

export type Personal = { assistantName: string; eyeColor: string; accentColor: string; engine: Engine; voices: { de: string; en: string };
                         speakers: { de: string; en: string }; rate: number };
export type PersonalPatch = Partial<Omit<Personal, "voices" | "speakers">> & { voices?: Partial<Personal["voices"]>; speakers?: Partial<Personal["speakers"]> };

export const RATE_MIN = 100, RATE_MAX = 320, RATE_NORMAL = 185, RATE_STEP = 35;   // words per minute

export function personal(cfg: Config, store: Store): Personal {
  const p = store.data.personal ?? {};
  return {
    assistantName: p.assistantName || cfg.assistantName,
    eyeColor: p.eyeColor || cfg.look.eyeColor,
    accentColor: p.accentColor || cfg.look.accentColor,
    engine: p.engine || cfg.tts.engine,
    voices: { de: p.voices?.de || cfg.tts.voices.de, en: p.voices?.en || cfg.tts.voices.en },
    speakers: { de: p.speakers?.de || cfg.tts.qwen.speaker.de, en: p.speakers?.en || cfg.tts.qwen.speaker.en },
    rate: typeof p.rate === "number" ? p.rate : cfg.tts.rate,
  };
}
export function setPersonal(store: Store, patch: PersonalPatch) {
  store.update(s => {
    const p = s.personal ?? {};
    s.personal = { ...p, ...patch, voices: { ...p.voices, ...patch.voices },
                   ...(p.speakers || patch.speakers ? { speakers: { ...p.speakers, ...patch.speakers } } : {}) };
  });
}
// One step slower or faster from the current rate (0 = the voice's own, about RATE_NORMAL), or back to normal.
export function nextRate(rate: number, change: "slower" | "faster" | "normal"): number {
  if (change === "normal") return 0;
  const r = (rate || RATE_NORMAL) + (change === "slower" ? -RATE_STEP : RATE_STEP);
  return Math.min(RATE_MAX, Math.max(RATE_MIN, r));
}
export const isColor = (c: unknown): c is string => typeof c === "string" && /^#[0-9a-f]{6}$/i.test(c);
