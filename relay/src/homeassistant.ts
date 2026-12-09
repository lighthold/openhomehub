// Home Assistant asked by the relay itself (config homeAssistant), for devices that hold no Home Assistant token: the
// installer's generic image never has one. The token stays in config.json on the Mac (mode 600) and goes only to Home
// Assistant, as it would from the device; it never travels to a device or over the device socket. A device built with
// its own HA_URL/HA_TOKEN (make_secrets.sh, firmware home.cpp) keeps asking Home Assistant itself when this is empty.
// The same call and the same answer as the firmware's home.cpp: POST <url>/api/conversation/process with the sentence
// and its language, response.response_type (action_done, query_answer or error, then data.code), and the spoken
// answer response.speech.plain.speech, cut to 300 characters
// (https://developers.home-assistant.io/docs/intent_conversation_api/). Never logs the sentence, the answer or the token.
import type { HomeAnswer } from "./tools.ts";

export const HA_TIMEOUT_MS = 8000;          // as the device (home.cpp HTTP_TIMEOUT_MS)
const MAX_SPEECH = 300;

export type HomeAssistantConfig = { url: string; token: string };
export const homeAssistantSet = (c: HomeAssistantConfig | undefined) => !!c?.url && !!c.token;

export async function askHomeAssistant(c: HomeAssistantConfig, text: string, lang: string,
                                       fetchImpl: typeof fetch = fetch, timeoutMs = HA_TIMEOUT_MS): Promise<HomeAnswer> {
  if (!homeAssistantSet(c)) return { err: "not set up" };
  let res: Response;
  try {
    res = await fetchImpl(`${c.url.replace(/\/+$/, "")}/api/conversation/process`, {
      method: "POST", signal: AbortSignal.timeout(timeoutMs),
      headers: { authorization: `Bearer ${c.token}`, "content-type": "application/json" },
      body: JSON.stringify(lang === "de" || lang === "en" ? { text, language: lang } : { text }),
    });
  } catch { return { err: "unreachable" }; }
  if (res.status === 401 || res.status === 403) return { err: "unauthorized" };
  if (res.status !== 200) return { err: `http ${res.status}` };
  let d: { response?: { response_type?: unknown; speech?: { plain?: { speech?: unknown } }; data?: { code?: unknown } } };
  try { d = await res.json() as typeof d; } catch { return { err: "bad answer" }; }
  const type = typeof d?.response?.response_type === "string" ? d.response.response_type : "";
  const speech = typeof d?.response?.speech?.plain?.speech === "string" ? [...d.response.speech.plain.speech].slice(0, MAX_SPEECH).join("") : "";
  const code = typeof d?.response?.data?.code === "string" ? d.response.data.code.slice(0, 40) : undefined;
  return { ok: type !== "error", type: type.slice(0, 20), speech, ...(code ? { code } : {}) };
}
