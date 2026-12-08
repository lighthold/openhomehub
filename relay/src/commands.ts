// Voice commands the relay handles itself, before (and instead of) the agent: quick notes, meeting mode and the
// personal settings, and "neues Gespräch" (a fresh agent conversation). They work the same with every agent and need no model. Also the yes/no of a spoken approval.
// German and English; a command must start the utterance (after the assistant's name, if it was said).
// Pure functions, no I/O.
import type { Engine } from "./tts.ts";

export type Command =
  | { kind: "note"; text: string }
  | { kind: "meeting_start" }
  | { kind: "meeting_stop" }
  | { kind: "new_conversation" }
  | { kind: "rename"; name: string }
  | { kind: "rate"; change: "slower" | "faster" | "normal" }
  | { kind: "voice"; name: string }
  | { kind: "engine"; engine: Engine }
  | { kind: "color"; target: "eye" | "accent"; hex: string };

// Colour words to the hex colours the device shows.
export const COLORS: Record<string, string> = {
  weiß: "#FFFFFF", weiss: "#FFFFFF", white: "#FFFFFF", rot: "#FF3B30", red: "#FF3B30", grün: "#39FF14", gruen: "#39FF14",
  green: "#39FF14", blau: "#2F80FF", blue: "#2F80FF", gelb: "#FFD60A", yellow: "#FFD60A", orange: "#FF9500",
  lila: "#AF52DE", violett: "#AF52DE", purple: "#AF52DE", violet: "#AF52DE", pink: "#FF2D95", rosa: "#FF2D95",
  türkis: "#00E5FF", tuerkis: "#00E5FF", cyan: "#00E5FF", turquoise: "#00E5FF", gold: "#FFC400", amber: "#FFB000",
  bernstein: "#FFB000",
};

// Drops a leading "Orb," / "Hey Orb" and surrounding punctuation and spaces.
export function strip(text: string, assistant: string): string {
  let t = text.trim().replace(/^["'„“»«\s]+|["'“”»«\s]+$/g, "");
  const name = assistant.trim().replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
  if (name) t = t.replace(new RegExp(`^(?:(?:hey|hi|hallo|ok|okay)\\s+)?${name}\\b[\\s,.!:;-]*`, "i"), "");
  return t.trim();
}
const unpunct = (s: string) => s.replace(/[.!?…]+$/u, "").trim();

export function parseCommand(text: string, assistant: string): Command | null {
  const t = strip(text, assistant);
  if (!t) return null;
  let m: RegExpExecArray | null;
  // Quick notes: "Notiere, dass ...", "Merk dir: ...", "Note that ...", "Take a note: ..." (Hex may write the colon as a
  // comma or a full stop: "Take a note. Buy milk.")
  m = /^(?:bitte\s+)?(?:notiere?|notiz|merke? dir|schreib(?:e)?(?: dir)? auf|note that|note down|note|make a note(?: that)?|take a note(?: that)?|write down|remember that)\b(?:\s+bitte)?[\s,.:;-]*(?:(?:dass|that)\s+)?(.+)$/isu.exec(t);
  if (m && unpunct(m[1]).length >= 2) return { kind: "note", text: m[1].trim() };
  const low = unpunct(t.toLowerCase());
  if (isMeetingStop(low)) return { kind: "meeting_stop" };
  // A fresh conversation: "Neues Gespräch", "Starte ein neues Gespräch", "New conversation", "Let's start over"
  if (/^(?:(?:bitte\s+)?(?:starte?|beginne?|fang(?:e)?)\s+)?(?:ein(?:e)?\s+)?neue[ns]?\s+(?:gespräch|unterhaltung|thema|chat)(?:\s+(?:an|bitte))?$|^(?:lass uns\s+)?(?:von vorne?|neu) (?:anfangen|beginnen)$|^(?:(?:please\s+)?(?:start|begin)\s+(?:a\s+)?)?new\s+(?:conversation|chat|topic)(?:\s+please)?$|^(?:let'?s\s+)?start over$/u.test(low))
    return { kind: "new_conversation" };
  if (/^(?:(?:starte?|beginne?)\s+(?:(?:das|die|ein|eine|den)\s+)?(?:meeting|besprechung|aufnahme)(?:\s*-?\s*modus)?|(?:meeting|besprechung)s?\s*-?\s*modus(?:\s+an)?|(?:meeting|besprechung|aufnahme)\s+(?:starten|beginnen)|nimm\s+(?:das|die|den)\s+(?:meeting|besprechung|termin)\s+auf|(?:start|begin)\s+(?:(?:the|a)\s+)?(?:meeting|recording)(?:\s+mode)?|meeting mode(?:\s+on)?|record\s+(?:the|this|our)\s+meeting)$/u.test(low))
    return { kind: "meeting_start" };
  // Rename: "Nenne dich Nova", "Du heißt ab jetzt Nova", "Call yourself Nova", "Your name is Nova"
  m = /^(?:nenn(?:e)? dich|hei(?:ß|ss)e? ab jetzt|du hei(?:ß|ss)t (?:ab )?jetzt|dein name ist(?: ab jetzt| jetzt)?|call yourself|your name is(?: now)?|change your name to|from now on you(?:'re| are) called)\s+(.+)$/iu.exec(t);
  if (m) {
    const name = unpunct(m[1]).replace(/^["'„“»«]+|["'“”»«]+$/g, "").trim();
    if (name && name.length <= 16 && name.split(/\s+/).length <= 2 && /^[\p{L}\p{N}][\p{L}\p{N} '-]*$/u.test(name)) return { kind: "rename", name };
  }
  // Speaking rate
  m = /^(?:bitte\s+)?(?:sprich|rede)\s+(?:(?:etwas|ein bisschen|ein wenig|bitte|wieder|noch)\s+)*(langsamer|schneller|normal(?:\s+schnell)?)(?:\s+bitte)?$|^(?:please\s+)?(?:speak|talk)\s+(?:(?:a bit|a little|more|again)\s+)*(slower|faster|more slowly|more quickly|slowly|quicker|normally|at normal speed)(?:\s+please)?$/iu.exec(low);
  if (m) {
    const w = (m[1] ?? m[2]).toLowerCase();
    return { kind: "rate", change: /langsam|slow/.test(w) ? "slower" : /schnell|fast|quick/.test(w) && !/normal/.test(w) ? "faster" : "normal" };
  }
  // Voice engine: "Sprich mit der Qwen-Stimme", "Nimm wieder die macOS-Stimme", "Use the ElevenLabs voice"
  m = /^(?:bitte\s+)?(?:(?:sprich|rede)\s+(?:(?:wieder|bitte|ab jetzt|jetzt)\s+)*mit|(?:nimm|benutze?|verwende|nutze|wechsle zu|wechsel zu|schalte? (?:auf|zu|um auf))(?:\s+(?:wieder|bitte|ab jetzt|jetzt))*)\s+(?:(?:der|die|deiner)\s+)?(.+?)[\s-]*stimme(?:\s+(?:um|an))?$|^(?:please\s+)?(?:use|switch to|speak with|talk with|go back to|switch back to)\s+(?:the\s+)?(.+?)\s+voices?$|^(?:please\s+)?(?:use|switch to|speak with|go back to|switch back to)\s+(.+?)$/iu.exec(unpunct(t));
  if (m) { const e = engineWord(m[1] ?? m[2] ?? m[3]); if (e) return { kind: "engine", engine: e }; }
  // Voice: "Nimm die Stimme Petra", "Use the voice Daniel", "Use Daniel's voice"
  m = /^(?:nimm|benutze?|verwende|nutze)\s+(?:die\s+)?stimme(?:\s+von)?\s+(.+)$|^(?:use|switch to)\s+(?:the\s+)?voice\s+(.+)$|^(?:use|switch to)\s+(.+?)(?:'s)?\s+voice$/iu.exec(unpunct(t));
  if (m) {
    const name = (m[1] ?? m[2] ?? m[3]).trim(), e = engineWord(name);
    if (e) return { kind: "engine", engine: e };                      // "Nimm die Stimme Qwen"
    if (name && name.length <= 40) return { kind: "voice", name };
  }
  // Colours: "Mach deine Augen blau", "Augenfarbe rot", "Akzentfarbe grün", "Make your eyes blue", "Accent colour green"
  const words = low.split(/[^\p{L}]+/u).filter(Boolean);
  const about = words.find(w => /^(?:augen|augenfarbe|eye|eyes|akzent|akzentfarbe|accent|farbe|color|colour)$/.test(w));
  if (about && words.length <= 8 && /^(?:mach|mache|färbe|faerbe|ändere|aendere|setz|setze|stell|stelle|make|turn|set|change|augen|augenfarbe|akzent|akzentfarbe|eye|accent|deine|your)$/.test(words[0])) {
    const word = words.find(w => w in COLORS);
    if (word) return { kind: "color", target: /auge|eye/.test(about) ? "eye" : "accent", hex: COLORS[word] };
  }
  return null;
}

// An engine as Hex may write it: "Qwen", "Quen", "Kwen", "Queen" (and Cohere Transcribe 2's "Quäin", "Zween", "Quinn");
// "macOS", "Mac", "Apple"; "ElevenLabs", "11 Labs"; "Fish Audio", "Fisch".
export function engineWord(w: string): Engine | null {
  const x = w.toLowerCase().replace(/[\s-]+/g, " ").trim();
  if (/^(?:q ?wen|quen|kwen+|queen|qu[äa]e?in|zween|quinn|qwen ?3|qwen ?tts)$/.test(x)) return "qwen";
  if (/^(?:mac ?os|mac|apple|macintosh|mac os x)$/.test(x)) return "macos";
  if (/^(?:eleven ?labs|11 ?labs|eleven)$/.test(x)) return "elevenlabs";
  if (/^(?:fish|fisch)(?: ?audio)?$/.test(x)) return "fishaudio";
  return null;
}

// "Meeting beenden", "Stopp die Aufnahme", "Stop the meeting". Strict: the whole (short) utterance must be the
// command, so a meeting that talks about stopping something is not cut off.
export function isMeetingStop(text: string): boolean {
  const low = unpunct(text.toLowerCase().trim());
  if (low.split(/\s+/).length > 6) return false;
  return /^(?:(?:\S+[\s,]+)?(?:beende|stoppe?|stopp|halte)\s+(?:(?:das|die|den)\s+)?(?:meeting|besprechung|aufnahme)(?:\s+an)?|(?:\S+[\s,]+)?(?:meeting|besprechung|aufnahme)\s+(?:beenden|stoppen|stop|stopp|ende|aus|zu ende)|(?:\S+[\s,]+)?(?:stop|end|finish)\s+(?:(?:the|this)\s+)?(?:meeting|recording)|meeting mode off)$/u.test(low);
}

// A spoken answer to an approval question. Anything that says no wins, so "ja, nein, lieber nicht" is a no. A yes must be
// the whole (short) utterance and an explicit yes phrase: "Okay, und dann gehen wir zum nächsten Punkt" is neither,
// so the question keeps waiting and, with no clear answer, times out to a deny.
const wordRe = (alts: string) => new RegExp(`(?<![\\p{L}'])(?:${alts})(?![\\p{L}'])`, "iu");
const NO = wordRe("nein|nee|nö|nicht|ablehnen|abgelehnt|ablehnung|abbrechen|stopp?|no|nope|nah|deny|don't|do not|cancel|never|niemals");
const YES: ReadonlySet<string> = new Set(["ja", "ja bitte", "yes", "yes please", "erlauben", "allow", "genehmigen"]);
const YES_MAX_WORDS = 3;
export function parseYesNo(text: string): "yes" | "no" | null {
  if (NO.test(text)) return "no";
  const words = text.toLowerCase().replace(/[^\p{L}\p{N}\s'-]+/gu, " ").split(/\s+/).filter(Boolean);
  if (words.length && words.length <= YES_MAX_WORDS && YES.has(words.join(" "))) return "yes";
  return null;
}
