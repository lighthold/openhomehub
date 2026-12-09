// Builds the web installer's site (GitHub Pages, .github/workflows/release.yml) from the generic images.
//   node tools/install_site.mjs <version> <out dir> <esp-web-tools dist/web dir> <firmware/build/<board>-generic/web>...
// Each board's folder comes from `GENERIC=1 BOARD=<board> firmware/build.sh` (its parts and offsets.json). The site is
// docs/install/ (the page), esp-web-tools/ (ESP Web Tools, Apache-2.0, checked by the workflow against its npm
// integrity), and per board firmware/<board>/ with the parts and manifest-<board>.json, the file ESP Web Tools reads:
// it connects to the board over Web Serial, picks the build for the chip it finds (ESP32-P4 or ESP32-S3) and writes
// each part at its offset. Parts rather than the one merged file: an update keeps Wi-Fi and the pairing unless the
// owner ticks "erase" in the installer's dialog (new_install_prompt_erase), and it skips the empty flash (under a
// third of the merged file).
// The firmware speaks no Improv, so the dialog does not wait for it (new_install_improv_wait_time 0).
// Local preview: node tools/install_site.mjs dev /tmp/site <dist/web> firmware/build/*-generic/web, then serve /tmp/site
// over http://localhost (Web Serial needs a secure context; localhost counts).
import { cpSync, existsSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { basename, dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const BOARDS = {
  orb: { name: "OpenHomeHub Orb", chip: "ESP32-P4" },
  cube: { name: "OpenHomeHub Cube", chip: "ESP32-P4" },
  "orb-mini": { name: "OpenHomeHub Orb mini", chip: "ESP32-S3" },
  "cube-mini": { name: "OpenHomeHub Cube mini", chip: "ESP32-S3" },
};
const PARTS = [["bootloader", "bootloader.bin"], [null, "partitions.bin", 0x8000], ["otadata", "boot_app0.bin"],
               ["app0", "app.bin"], ["model", "wakewords.bin"]];

const [version, out, ewt, ...boards] = process.argv.slice(2);
if (!version || !out || !ewt || !boards.length || !/^[\w.+-]{1,40}$/.test(version)) {
  console.error("usage: node tools/install_site.mjs <version> <out dir> <esp-web-tools dist/web> <board web dir>...");
  process.exit(2);
}
if (!existsSync(join(ewt, "install-button.js"))) throw new Error(`${ewt}: no install-button.js (ESP Web Tools dist/web)`);

const root = join(dirname(fileURLToPath(import.meta.url)), "..");
mkdirSync(out, { recursive: true });
cpSync(join(root, "docs/install"), out, { recursive: true });
cpSync(ewt, join(out, "esp-web-tools"), { recursive: true });
const done = [];
for (const dir of boards) {
  const o = JSON.parse(readFileSync(join(dir, "offsets.json"), "utf8"));
  const b = BOARDS[o.board];
  if (!b || `ESP32-${o.chip.slice(5).toUpperCase()}` !== b.chip) throw new Error(`${dir}: unknown board or chip ${o.board} ${o.chip}`);
  const dest = join(out, "firmware", o.board);
  mkdirSync(dest, { recursive: true });
  const parts = PARTS.map(([key, file, fixed]) => {
    const offset = fixed ?? Number(o[key]);
    if (!Number.isInteger(offset) || offset < 0) throw new Error(`${dir}: no offset for ${file}`);
    cpSync(join(dir, file), join(dest, file));
    return { path: `firmware/${o.board}/${file}`, offset };
  });
  const manifest = { name: b.name, version, new_install_prompt_erase: true, new_install_improv_wait_time: 0,
                     builds: [{ chipFamily: b.chip, parts }] };
  writeFileSync(join(out, `manifest-${o.board}.json`), JSON.stringify(manifest, null, 2) + "\n");
  done.push(o.board);
}
writeFileSync(join(out, "version.json"), JSON.stringify({ version, boards: done }) + "\n");
console.log(`site in ${out}: ${done.join(", ")} (${basename(ewt)} as esp-web-tools/)`);
