// Over-the-air firmware, one image per board, in <dataDir>/firmware/<board>.bin with <board>.json beside it
// ({version, size, md5, sig, at, board}). POST /fw (OTA token) stores an image after the same checks as before: ESP image
// magic, the board's chip id in the header and exactly one "OPENHOMEHUB-BOARD:<board>;" tag, and only with its ed25519
// signature (otasign.ts), which the device checks. An image can also be placed there by hand: the relay reads the
// .json on every offer.
import { createHash } from "node:crypto";
import { mkdirSync, readFileSync, renameSync, rmSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { imageProblem, RELEASE_VERSION } from "./logic.ts";
import { SIG_HEX } from "./otasign.ts";

export const FW_MAX = 0x600000;   // app slot size (6 MB each in firmware/openhomehub/partitions_p4.csv)
export type FwMeta = { version: string; size: number; md5: string; sig?: string; at: string; board: string };

export class Firmware {
  private dir: string;
  constructor(dir: string) { this.dir = dir; }
  private path(board: string, ext: "bin" | "json") { return join(this.dir, `${board}.${ext}`); }

  meta(board: string): FwMeta | null {
    try { return JSON.parse(readFileSync(this.path(board, "json"), "utf8")); } catch { return null; }
  }
  image(board: string): Uint8Array | null {
    const m = this.meta(board);
    if (!m) return null;
    try { const b = readFileSync(this.path(board, "bin")); return b.length === m.size ? b : null; } catch { return null; }
  }
  remove(board: string) { rmSync(this.path(board, "json"), { force: true }); rmSync(this.path(board, "bin"), { force: true }); }
  // Stores an image, or returns why not. No half-written image is ever offered: the metadata goes last.
  put(board: string, version: string, img: Uint8Array, sig: string): { ok: true; meta: FwMeta } | { ok: false; error: string } {
    if (!RELEASE_VERSION.test(version)) return { ok: false, error: "x-fw-version must look like 0.5" };
    const problem = imageProblem(board, img, FW_MAX);
    if (problem) return { ok: false, error: problem };
    if (!SIG_HEX.test(sig)) return { ok: false, error: "x-fw-sig missing: the image must be signed (ota_push.sh signs it)" };
    mkdirSync(this.dir, { recursive: true });
    rmSync(this.path(board, "json"), { force: true });
    writeFileSync(this.path(board, "bin") + ".tmp", img); renameSync(this.path(board, "bin") + ".tmp", this.path(board, "bin"));
    const meta: FwMeta = { version, size: img.byteLength, md5: createHash("md5").update(img).digest("hex"), sig, at: new Date().toISOString(), board };
    writeFileSync(this.path(board, "json"), JSON.stringify(meta));
    return { ok: true, meta };
  }
}
