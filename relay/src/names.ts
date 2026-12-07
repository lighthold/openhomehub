// The project's name where the system sees it (folders, environment variables, keychain items), and the names it had
// before it was published as OpenHomeHub. An install from that time keeps working without a step by the owner: the
// old environment variables (DESK_ORB_*) and keychain items (desk-orb-*) are read when the new ones are not set, and
// the old folders (~/Library/Application Support/desk-orb, ~/.config/desk-orb) are moved to their new place once, the
// first time the relay or one of its scripts starts, if the new folder does not exist yet. Only that move is logged.
import { existsSync, mkdirSync, renameSync } from "node:fs";
import { homedir } from "node:os";
import { dirname, join } from "node:path";

export const NAME = "openhomehub";
const LEGACY_NAME = "desk-orb";

// OPENHOMEHUB_<key>, else the old DESK_ORB_<key>; an empty value counts as unset.
export function envVar(key: string, env: NodeJS.ProcessEnv = process.env): string | undefined {
  return env[`OPENHOMEHUB_${key}`] || env[`DESK_ORB_${key}`] || undefined;
}

// The keychain service for an item ("elevenlabs" -> "openhomehub-elevenlabs"), and its old name.
export const keychainService = (item: string) => `${NAME}-${item}`;
export const legacyKeychainService = (item: string) => `${LEGACY_NAME}-${item}`;

export type Moved = { from: string; to: string };
// Moves the folder `from` to `to` when `to` does not exist and `from` does; returns what moved, or null.
export function migrateDir(from: string, to: string): Moved | null {
  if (existsSync(to) || !existsSync(from)) return null;
  mkdirSync(dirname(to), { recursive: true });
  renameSync(from, to);
  return { from, to };
}

const appSupport = (home: string, name: string) => join(home, "Library", "Application Support", name);
const dotConfig = (home: string, name: string) => join(home, ".config", name);
export const defaultDataDir = (home = homedir()) => appSupport(home, NAME);

// A path as ~/..., so a log line does not carry the owner's user name.
export const tilde = (p: string, home = homedir()) => (p === home || p.startsWith(home + "/") ? "~" + p.slice(home.length) : p);
const toStderr = (m: Moved) => process.stderr.write(`moved ${tilde(m.from)} to ${tilde(m.to)} (the project is now OpenHomeHub)\n`);

// ~/.config/openhomehub (the OTA and wake-model signing keys), moved there from ~/.config/desk-orb on first use.
export function configDir(home = homedir(), note: (m: Moved) => void = toStderr): string {
  const dir = dotConfig(home, NAME), m = migrateDir(dotConfig(home, LEGACY_NAME), dir);
  if (m) note(m);
  return dir;
}

// Both moves, for the relay's start. The data folder moves only when no environment variable names another one.
export function migrateLegacyDirs(env: NodeJS.ProcessEnv = process.env, home = homedir()): Moved[] {
  const moved: Moved[] = [];
  if (!envVar("DATA", env)) { const m = migrateDir(appSupport(home, LEGACY_NAME), appSupport(home, NAME)); if (m) moved.push(m); }
  configDir(home, m => moved.push(m));
  return moved;
}
