// Changes to config.json that the relay makes itself: a paired device is added (pairing.ts) the way an owner writes one
// by hand ({"token", "name", "room"}, plus "hw", the chip id it reported), and an unpaired one removed. The rest of the
// file stays as it was (key order included; JSON has no comments to lose). Written to a temporary file next to it and
// renamed over it, mode 600 like the original, so a crash never leaves half a file and the token is never readable by
// other users.
import { randomBytes } from "node:crypto";
import { chmodSync, readFileSync, renameSync, writeFileSync } from "node:fs";
import { devicesOf, validate, type Config, type DeviceConfig } from "./config.ts";

type Raw = Record<string, unknown> & { devices?: DeviceConfig[] };
const read = (file: string): Raw => {
  const raw = JSON.parse(readFileSync(file, "utf8")) as unknown;
  if (typeof raw !== "object" || raw === null || Array.isArray(raw)) throw new Error(`${file} is not a JSON object`);
  return raw as Raw;
};
function write(file: string, raw: Raw) {
  const tmp = `${file}.${randomBytes(4).toString("hex")}.tmp`;
  writeFileSync(tmp, JSON.stringify(raw, null, 2) + "\n", { mode: 0o600 });
  chmodSync(tmp, 0o600);
  renameSync(tmp, file);
}
export const newToken = () => randomBytes(24).toString("base64url");   // 32 characters, as install.sh makes them

// A device that paired: a new entry, or (same chip id) a new token for the entry it already has. The live config `cfg`
// is changed the same way, after the file was written; a change that would make the config invalid is refused.
export function pairDevice(cfg: Config, d: { hw: string; name: string; room: string }, token = newToken()): { entry: DeviceConfig; replaced: boolean } {
  const raw = read(cfg.file);
  const list = Array.isArray(raw.devices) ? raw.devices : [];
  const at = list.findIndex(x => x?.hw === d.hw);
  // Paired again: the same id (its state folder, its saved conversation) even when the name changes.
  const oldId = at >= 0 ? devicesOf({ devices: list, deviceTokens: [] })[at].id : "";
  const entry: DeviceConfig = at >= 0 ? { ...list[at], token, name: d.name, room: d.room, ...(list[at].id || devicesOf({ devices: [{ token, name: d.name, room: "" }], deviceTokens: [] })[0].id === oldId ? {} : { id: oldId }) }
    : { token, name: d.name, room: d.room, hw: d.hw };
  const next = at >= 0 ? list.map((x, i) => (i === at ? entry : x)) : [...list, entry];
  validate({ ...cfg, devices: next.map(x => ({ ...x })) });        // throws "config: ..." on a duplicate name and the like
  write(cfg.file, { ...raw, devices: next });
  cfg.devices = next.map(x => ({ ...x }));
  return { entry, replaced: at >= 0 };
}

// Removes a device by id (devices[] only; a token listed in the older deviceTokens is edited by hand) (devicesOf: the name in lower case unless set). Its state folder stays.
export function unpairDevice(cfg: Config, id: string): DeviceConfig | null {
  const raw = read(cfg.file);
  const list = Array.isArray(raw.devices) ? raw.devices : [];
  const ids = devicesOf({ devices: list, deviceTokens: [] }).map(x => x.id);
  const at = ids.indexOf(id);
  if (at < 0) return null;
  const next = list.filter((_, i) => i !== at);
  write(cfg.file, { ...raw, devices: next });
  cfg.devices = next.map(x => ({ ...x }));
  return list[at];
}
