#!/usr/bin/env bash
# Compiles firmware/openhomehub into firmware/build/ with the pinned toolchain (run ./setup_toolchain.sh once first).
#   [BOARD=orb|cube|orb-mini|cube-mini] ./build.sh [extra arduino-cli compile flags, e.g. --clean or -v]
# The image lands in firmware/build/$BOARD/. With EXTRA_FLAGS set (one-off compiler flags, e.g.
# EXTRA_FLAGS=-DAIRPLAY_ENABLED=1) it lands in firmware/build/$BOARD-custom/ instead, so ota_push.sh (which takes
# build/$BOARD/) never ships such an image by accident.
# Without secrets.h the image holds no relay address and no token: the device finds the relay on the LAN and pairs
# with it (relay/README.md, "Pairing a device"). secrets.h (make_secrets.sh) builds them in, as before.
# OTA signing: the firmware takes only images signed with your key. A build writes ota_pubkey.h (generated,
# git-ignored) from ~/.config/openhomehub/ota-signing.key (OPENHOMEHUB_OTA_KEY elsewhere), which is created on first
# use; keep that key, or devices built with it can no longer be updated over the air. Without Node 24 and without an
# existing ota_pubkey.h the build stops.
# GENERIC=1 builds the web installer's image (.github/workflows/release.yml) into firmware/build/$BOARD-generic/:
# nothing of the builder's goes in (no secrets.h, no ota_pubkey.h, no signing key; baked.h), the device takes its keys
# when it pairs, and openhomehub-$BOARD.bin is the whole flash in one file (esptool merge-bin) next to the parts.
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/arduino_env.sh"

GENERIC="${GENERIC:-0}"
release=$(sed -n 's/^#define FW_RELEASE "\([^"]*\)".*/\1/p' "$SKETCH_DIR/config.h")
[[ $release =~ ^[0-9]{1,9}(\.[0-9]{1,9}){0,3}$ ]] || { echo "invalid FW_RELEASE in config.h" >&2; exit 1; }
version=$release
if [ -n "${FW_RELEASE_TAG:-}" ]; then
  [ "$FW_RELEASE_TAG" = "v$release" ] && [ -z "${FW_DEV_REVISION:-}" ] || {
    echo "expected FW_RELEASE_TAG=v$release and no FW_DEV_REVISION" >&2; exit 1; }
elif [ "$GENERIC" = 1 ]; then
  revision=${FW_DEV_REVISION:-}
  if [ -z "$revision" ]; then
    revision=$(git -C "$FW_DIR" rev-parse --verify HEAD 2>/dev/null || echo 0000000)
    revision=${revision:0:7}
  fi
  [[ $revision =~ ^[0-9a-f]{7}$ ]] || { echo "expected seven lowercase hex digits in FW_DEV_REVISION" >&2; exit 1; }
  version="$release-dev.$revision"
fi
echo "firmware: $version"
OUT_DIR="$FW_DIR/build/$BOARD"
[ -n "${EXTRA_FLAGS:-}" ] && OUT_DIR="$FW_DIR/build/$BOARD-custom"
[ "$GENERIC" = 1 ] && OUT_DIR="$FW_DIR/build/$BOARD-generic"

[ -d "$ARDUINO_DIRECTORIES_DATA/packages/esp32/hardware/esp32/$ESP32_CORE_VERSION" ] || {
  echo "esp32 core $ESP32_CORE_VERSION not installed in $ARDUINO_HOME: run ./setup_toolchain.sh" >&2; exit 1; }

SIGN="$FW_DIR/../relay/scripts/ota-sign.ts"
if [ "$GENERIC" = 1 ]; then
  echo "generic image: no secrets.h, no built-in keys; the device pairs with the relay (baked.h)"
  # The wake-word store's model is signed with a throwaway key: a stored model is checked by its SHA-256, and new ones
  # from the relay with the key the device pins when it pairs (wake_store.cpp).
  THROWAWAY="$(mktemp -d)"
  trap 'rm -rf "$THROWAWAY"' EXIT
  export OPENHOMEHUB_WAKE_KEY="$THROWAWAY/wake.key"
elif [ ! -f "$SKETCH_DIR/secrets.h" ] || grep -q "relay.invalid" "$SKETCH_DIR/secrets.h"; then
  echo "no secrets.h: the device finds the relay on the LAN and pairs with it (make_secrets.sh builds an address in)"
else echo "secrets.h: relay address and token built in"; fi
if [ "$GENERIC" = 1 ]; then :
elif command -v node >/dev/null 2>&1 && node "$SIGN" header "$SKETCH_DIR/ota_pubkey.h"; then
  echo "OTA signing key: $(node "$SIGN" pubkey | cut -c1-16)... (${OPENHOMEHUB_OTA_KEY:-${DESK_ORB_OTA_KEY:-~/.config/openhomehub/ota-signing.key}})"
elif [ -f "$SKETCH_DIR/ota_pubkey.h" ]; then
  echo "WARNING: could not read the OTA signing key; building with the existing ota_pubkey.h"
else
  echo "ERROR: no ota_pubkey.h and no way to make it (needs Node 24: node relay/scripts/ota-sign.ts header $SKETCH_DIR/ota_pubkey.h)" >&2
  exit 1
fi
# Wake words: the bots' microWakeWord models, sent by the relay and kept in the "model" partition; the first flash
# writes wakewords.bin there (the default bot's "Okay Nabu"). EXTRA_FLAGS=-DWAKE_ESPSR=1 builds the esp-sr "Hi ESP"
# fallback instead, with srmodels.bin in that partition and no bots.
WAKE_ESPSR=0; case " ${EXTRA_FLAGS:-} " in *" -DWAKE_ESPSR=1 "*) WAKE_ESPSR=1 ;; esac
if [ "$WAKE_ESPSR" = 1 ]; then echo "wake word: esp-sr WakeNet \"Hi ESP\" (WAKE_ESPSR=1 fallback, no bots)"
else echo "wake words: microWakeWord models from the relay (wakewords.bin: Okay Nabu)"; fi

S="$SKETCH_DIR"
# The core takes the partition table from the sketch folder: copy this chip's table there (generated, git-ignored).
cp -f "$S/partitions_$CHIP.csv" "$S/partitions.csv"
echo "board: $BOARD ($BOARD_DEFINE, $CHIP)"
FLAGS="-D$BOARD_DEFINE -DLV_CONF_INCLUDE_SIMPLE -I$S -I$S/src/microfrontend -I$S/kissfft_inc"
[ "$GENERIC" = 1 ] && FLAGS="$FLAGS -DOPENHOMEHUB_GENERIC=1"
[ "$version" = "$release" ] || FLAGS="$FLAGS -DFW_DEV_REVISION=$revision"
# esp_audio_codec 2.6 (AirPlay's AAC decoder, setup_toolchain.sh) supports P4 silicon v3 only: ap_config.h leaves AAC
# out of pre-v3 images (AirPlay there plays ALAC, our own decoder).
if [ "$CHIP" = p4 ] && [ "$CHIP_VARIANT" = prev3 ]; then FLAGS="$FLAGS -DCHIP_P4_PREV3=1"; fi
# Extra compiler flags for a one-off build, e.g. EXTRA_FLAGS=-DAIRPLAY_ENABLED=1 BOARD=orb ./build.sh
if [ -n "${EXTRA_FLAGS:-}" ]; then
  echo "EXTRA_FLAGS: $EXTRA_FLAGS (custom image: $OUT_DIR, not used by ota_push.sh)"
  FLAGS="$FLAGS $EXTRA_FLAGS"
fi
mkdir -p "$OUT_DIR"
APP_MAX=$(awk -F, '$1 ~ /^app0/ {gsub(/ /,"",$5); print $5}' "$S/partitions.csv")   # app0 size
APP_MAX=$((APP_MAX))
# PartitionScheme=custom allows a sketch as large as the whole flash: tell arduino-cli the real app slot size.
arduino-cli compile -b "$FQBN" \
  --build-property "compiler.cpp.extra_flags=$FLAGS" \
  --build-property "compiler.c.extra_flags=$FLAGS" \
  --build-property "upload.maximum_size=$APP_MAX" \
  --output-dir "$OUT_DIR" "$@" "$S"

BIN="$OUT_DIR/openhomehub.ino.bin"
SIZE=$(wc -c < "$BIN" | tr -d ' ')
echo "image $BIN: $SIZE bytes of $APP_MAX ($((SIZE * 100 / APP_MAX))% of the app partition, $((APP_MAX - SIZE)) free)"
[ "$SIZE" -le "$APP_MAX" ] || { echo "ERROR: image larger than the app partition" >&2; exit 1; }
LIBS_DIR=esp32p4-libs; [ "$CHIP_VARIANT" = prev3 ] && LIBS_DIR=esp32p4_es-libs; [ "$CHIP" = s3 ] && LIBS_DIR=esp32s3-libs
if grep -q '^CONFIG_ESP_MATTER_ENABLE_DATA_MODEL=y' "$ARDUINO_DIRECTORIES_DATA/packages/esp32/tools/$LIBS_DIR/$ESP32_CORE_VERSION/sdkconfig" 2>/dev/null
then echo "matter: in this image (docs/matter.md)"
else echo "matter: not in this image (this core's $CHIP libraries have no esp-matter; P4: ./build_p4_matter_libs.sh)"; fi
if [ "$CHIP" = p4 ] && LC_ALL=C grep -aqF '[thread] started,' "$BIN" && LC_ALL=C grep -aqF '[hub] accepted' "$BIN"; then
  echo "hub: Matter On/Off controller and Thread border router included (docs/hub.md)"
fi
# The "model" partition: wakewords.bin (the wake-word store with "Okay Nabu", relay/src/wakeword.ts storeImage), or for
# the WAKE_ESPSR=1 fallback the esp-sr models ("Hi ESP" WakeNet) (offset from the partition table). arduino-cli only copies them when the sketch
# uses the ESP_SR library, which this sketch drives directly, so take them from the core's libraries for this chip.
# A table whose model partition is smaller than the core's srmodels.bin would get a trimmed copy with only the models
# in SR_KEEP (default wn9_hiesp; trim_srmodels.py lists what the core has if a name is wrong); none is that small now.
SR="$ARDUINO_DIRECTORIES_DATA/packages/esp32/tools/$LIBS_DIR/$ESP32_CORE_VERSION/esp_sr/srmodels.bin"
MODEL_OFF=$(awk -F, '$1 ~ /^model/ {gsub(/ /,"",$4); print $4}' "$S/partitions.csv")
MODEL_SIZE=$(awk -F, '$1 ~ /^model/ {gsub(/ /,"",$5); print $5}' "$S/partitions.csv")
rm -f "$OUT_DIR/srmodels.bin" "$OUT_DIR/wakewords.bin"
if [ "$WAKE_ESPSR" = 0 ] && [ -n "$MODEL_OFF" ]; then
  node "$SIGN" wake-image "$OUT_DIR/wakewords.bin" "$((MODEL_SIZE))" || { echo "ERROR: cannot write wakewords.bin (needs Node 24)" >&2; exit 1; }
  echo "wake words $OUT_DIR/wakewords.bin ($(wc -c < "$OUT_DIR/wakewords.bin" | tr -d ' ') bytes of $((MODEL_SIZE)); flash to $MODEL_OFF)"
elif [ -f "$SR" ] && [ -n "$MODEL_OFF" ]; then
  if [ "$(wc -c < "$SR" | tr -d ' ')" -le "$((MODEL_SIZE))" ]; then cp -f "$SR" "$OUT_DIR/srmodels.bin"
  else   # the full set (WakeNet, VADNet, MultiNet) does not fit: keep only the wake word the firmware uses
    python3 -I "$FW_DIR/trim_srmodels.py" "$SR" "$OUT_DIR/srmodels.bin" ${SR_KEEP:-wn9_hiesp}
  fi
  SR_BYTES=$(wc -c < "$OUT_DIR/srmodels.bin" | tr -d ' ')
  echo "wake models $OUT_DIR/srmodels.bin ($SR_BYTES bytes of $((MODEL_SIZE)); flash to $MODEL_OFF)"
  [ "$SR_BYTES" -le "$((MODEL_SIZE))" ] || { echo "ERROR: srmodels.bin larger than the model partition" >&2; exit 1; }
fi
# Which file goes where. arduino-cli also writes openhomehub.ino.merged.bin, which always puts the app at 0x10000 and
# boot_app0.bin at 0xe000 (the core's platform.txt). That only matches a table with otadata at 0xe000 and app0 at
# 0x10000 (the P4 boards). On the minis 0x10000 lies inside nvs, so a merged.bin (or `arduino-cli upload`) flash
# would not boot: delete it there, and write FLASH.txt for every board.
part_off() { awk -F, -v n="$1" '$1 ~ "^"n {gsub(/ /,"",$4); print $4}' "$S/partitions.csv"; }
OTADATA_OFF=$(part_off otadata); APP0_OFF=$(part_off app0)
if [ "$((OTADATA_OFF))" -ne $((0xe000)) ] || [ "$((APP0_OFF))" -ne $((0x10000)) ]; then
  rm -f "$OUT_DIR/openhomehub.ino.merged.bin"
  MERGED_NOTE="no merged.bin: its fixed offsets do not match this table"
else MERGED_NOTE="openhomehub.ino.merged.bin holds bootloader, table and app (not the wake words)"; fi
MODEL_FILE=""; for f in wakewords.bin srmodels.bin; do if [ -f "$OUT_DIR/$f" ]; then MODEL_FILE=$f; fi; done
BOOT_OFF=0x2000; [ "$CHIP" = s3 ] && BOOT_OFF=0x0
{ echo "# $BOARD: flash these files at these offsets (partitions_$CHIP.csv). $MERGED_NOTE."
  echo "# Port: P=/dev/cu.usbmodemXXXX. README_BUILD.md has first-flash, migration and update steps."
  echo "esptool --chip esp32$CHIP --port \$P -b 921600 write-flash \\"
  echo "  $BOOT_OFF openhomehub.ino.bootloader.bin \\"
  echo "  0x8000 openhomehub.ino.partitions.bin \\"
  [ -n "$MODEL_FILE" ] && echo "  $APP0_OFF openhomehub.ino.bin \\" && echo "  $MODEL_OFF $MODEL_FILE" \
    || echo "  $APP0_OFF openhomehub.ino.bin"
} > "$OUT_DIR/FLASH.txt"
echo "flash: $OUT_DIR/FLASH.txt ($MERGED_NOTE)"

# The generic image's files for the web installer and the release (.github/workflows/release.yml): the parts under the
# names the installer's manifests use, and the whole flash in one file. merge-bin puts every part at its offset and
# fills the gaps with 0xFF, so writing the merged file also clears nvs (Wi-Fi, pairing): a fresh install. It starts at
# the bootloader's offset (0x2000 on the P4), so it is written there (FLASH.txt).
if [ "$GENERIC" = 1 ]; then
  [ -n "$MODEL_FILE" ] || { echo "ERROR: the generic image needs wakewords.bin" >&2; exit 1; }
  ESPTOOL="$(ls -d "$ARDUINO_DIRECTORIES_DATA"/packages/esp32/tools/esptool_py/*/esptool 2>/dev/null | tail -1)"
  BOOT_APP0="$ARDUINO_DIRECTORIES_DATA/packages/esp32/hardware/esp32/$ESP32_CORE_VERSION/tools/partitions/boot_app0.bin"
  [ -x "$ESPTOOL" ] && [ -f "$BOOT_APP0" ] || { echo "ERROR: esptool or boot_app0.bin missing: run ./setup_toolchain.sh" >&2; exit 1; }
  W="$OUT_DIR/web"
  rm -rf "$W"; mkdir -p "$W"
  cp "$OUT_DIR/openhomehub.ino.bootloader.bin" "$W/bootloader.bin"
  cp "$OUT_DIR/openhomehub.ino.partitions.bin" "$W/partitions.bin"
  cp "$BOOT_APP0" "$W/boot_app0.bin"
  cp "$OUT_DIR/openhomehub.ino.bin" "$W/app.bin"
  cp "$OUT_DIR/$MODEL_FILE" "$W/wakewords.bin"
  "$ESPTOOL" --chip "esp32$CHIP" merge-bin -o "$W/openhomehub-$BOARD.bin" --target-offset "$BOOT_OFF" \
    --flash-mode keep --flash-freq keep --flash-size keep \
    "$BOOT_OFF" "$W/bootloader.bin" 0x8000 "$W/partitions.bin" "$OTADATA_OFF" "$W/boot_app0.bin" \
    "$APP0_OFF" "$W/app.bin" "$MODEL_OFF" "$W/wakewords.bin"
  # Offsets for the installer's manifest (tools/make_install_site.mjs).
  printf '{"board":"%s","chip":"esp32%s","bootloader":"%s","otadata":"%s","app0":"%s","model":"%s"}\n' \
    "$BOARD" "$CHIP" "$BOOT_OFF" "$OTADATA_OFF" "$APP0_OFF" "$MODEL_OFF" > "$W/offsets.json"
  { echo "# $BOARD, generic image: the whole flash in one file, from the bootloader's offset. It clears Wi-Fi and pairing."
    echo "esptool --chip esp32$CHIP --port \$P -b 921600 write-flash $BOOT_OFF openhomehub-$BOARD.bin"
  } > "$W/FLASH.txt"
  echo "generic: $W/openhomehub-$BOARD.bin ($(wc -c < "$W/openhomehub-$BOARD.bin" | tr -d ' ') bytes, write at $BOOT_OFF)"
fi
exit 0
