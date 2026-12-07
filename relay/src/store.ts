// One device's small state, kept in <dataDir>/devices/<id>/state.json: what the device said in hello, its alarms and
// timer (so the assistant can answer "which alarms are set?"), its long-lived agent session, its MCP token and the
// personal settings changed by voice. The single-device relay kept this in <dataDir>/state.json: migrateState moves it
// to the first device on the first start. Never anything that was said, seen or answered. Written atomically (temporary file, then rename) a moment after each change.
import { copyFileSync, existsSync, mkdirSync, readFileSync, renameSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import type { PersonalPatch } from "./personal.ts";

export type Alarm = { time: string; label?: string };
export type State = {
  device: { fw?: string; board?: string; cam?: boolean; matter?: boolean; home?: boolean; touch?: boolean };
  alarms: Alarm[];
  timerEnds: number;
  agentSession?: string;
  botSessions?: Record<string, string>;   // persistent mode: each bot's long-lived session (bots.ts)
  mcpToken?: string;
  personal?: PersonalPatch;     // the name, colours and voice changed by voice (personal.ts)
};

export class Store {
  data: State;
  private timer: ReturnType<typeof setTimeout> | null = null;
  private file: string;
  constructor(file: string) {
    this.file = file;
    let d: Partial<State> = {};
    try { d = JSON.parse(readFileSync(file, "utf8")); } catch { /* first start */ }
    this.data = { device: {}, alarms: [], timerEnds: 0, ...d };
  }
  update(f: (s: State) => void) {
    f(this.data);
    this.timer ??= setTimeout(() => this.flush(), 200);
  }
  flush() {
    if (this.timer) { clearTimeout(this.timer); this.timer = null; }
    mkdirSync(dirname(this.file), { recursive: true });
    writeFileSync(this.file + ".tmp", JSON.stringify(this.data, null, 1), { mode: 0o600 });
    renameSync(this.file + ".tmp", this.file);
  }
}

export const deviceStateFile = (dataDir: string, id: string) => join(dataDir, "devices", id, "state.json");

// The single-device layout (<dataDir>/state.json) becomes the first device's state, once: the file is copied to
// devices/<id>/state.json and the old one renamed to state.json.migrated. Returns whether it moved anything.
export function migrateState(dataDir: string, firstId: string): boolean {
  const old = join(dataDir, "state.json"), dest = deviceStateFile(dataDir, firstId);
  if (!existsSync(old) || existsSync(dest)) return false;
  mkdirSync(dirname(dest), { recursive: true, mode: 0o700 });
  copyFileSync(old, dest + ".tmp");
  renameSync(dest + ".tmp", dest);
  renameSync(old, old + ".migrated");
  return true;
}
