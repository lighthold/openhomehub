#!/usr/bin/env bash
# Installs the pinned firmware toolchain into firmware/.arduino (git-ignored). Safe to run again: already-installed
# versions are skipped and the ESP_TF patch is only applied once.
#   ./setup_toolchain.sh
# Needs: arduino-cli (installed with Homebrew if missing). Downloads about 1.5 GB on the first run.
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/arduino_env.sh"

if ! command -v arduino-cli >/dev/null 2>&1; then
  if command -v brew >/dev/null 2>&1; then brew install arduino-cli
  else echo "arduino-cli not found: install it (https://arduino.github.io/arduino-cli/latest/installation/)" >&2; exit 1; fi
fi
echo "arduino-cli: $(arduino-cli version)"
echo "toolchain home: $ARDUINO_HOME"
mkdir -p "$ARDUINO_DIRECTORIES_DATA" "$ARDUINO_DIRECTORIES_DOWNLOADS" "$ARDUINO_DIRECTORIES_USER"

arduino-cli core update-index
arduino-cli core install "esp32:esp32@$ESP32_CORE_VERSION"

arduino-cli lib update-index
for lib in "${LIBS[@]}"; do
  lib="${lib%%#*}"; lib="${lib%% *}"
  name="${lib%@*}"; want="${lib#*@}"
  have=$(arduino-cli lib list 2>/dev/null | awk -v n="$name" '$1==n{print $2}')
  if [ "$have" = "$want" ]; then echo "lib $name $want already installed"; continue; fi
  # --no-deps: dependencies are pinned explicitly above. Installing over another version replaces it.
  arduino-cli lib install --no-deps "$name@$want"
done

# ESP_TF: link its objects directly instead of as an archive. As a .a, members collide by basename (two common.cc,
# two kernel_util.cc) and the link fails with undefined TfLiteTypeGetName etc. (the wake-word engine links it).
props="$ARDUINO_DIRECTORIES_USER/libraries/ESP_TF/library.properties"
[ -f "$props" ] || { echo "ESP_TF not found at $props" >&2; exit 1; }
if grep -q '^dot_a_linkage=false$' "$props"; then
  echo "ESP_TF dot_a_linkage=false already set"
else
  tmp="$props.tmp"
  grep -v '^dot_a_linkage=' "$props" > "$tmp" || true
  echo 'dot_a_linkage=false' >> "$tmp"
  mv "$tmp" "$props"
  echo "ESP_TF patched: dot_a_linkage=false"
fi
# ESP_TF also bundles an older esp-nn. Under Arduino its ESP32-S3 kernels compile empty, so TFLM takes them from the
# core's esp-nn (libespressif__esp-nn.a), whose objects then clash with ESP_TF's reference ones ("multiple definition
# of esp_nn_fully_connected_s8_ansi"). The core's esp-nn declares every function ESP_TF's headers do, with the same
# prototypes, so ESP_TF's sources move out of src/ (not compiled there) and the core's esp-nn is the only one linked.
nn="$ARDUINO_DIRECTORIES_USER/libraries/ESP_TF/src/esp-nn"
if ls "$nn"/*.c "$nn"/*.S >/dev/null 2>&1; then
  mkdir -p "$ARDUINO_DIRECTORIES_USER/libraries/ESP_TF/extras/esp-nn-src"
  mv "$nn"/*.c "$nn"/*.S "$ARDUINO_DIRECTORIES_USER/libraries/ESP_TF/extras/esp-nn-src/"
  echo "ESP_TF patched: bundled esp-nn sources moved out (the core's esp-nn is linked)"
else
  echo "ESP_TF bundled esp-nn sources already moved out"
fi

# esp_audio_codec (Espressif, LicenseRef-Espressif-Modified-MIT: for Espressif chips only): the AAC-LC decoder of the
# AirPlay receiver (src/airplay/esp/, only linked with AIRPLAY_ENABLED=1 and AIRPLAY_AAC=1; ALAC is our own decoder).
# Not in the core or the Arduino library index, so the component-registry zip is turned into a precompiled Arduino
# library: flat headers in src/, the static archives in src/<build.mcu>/. 2.6.x needs ESP32-P4 silicon v3, so
# CHIP_VARIANT=prev3 images leave AAC out (src/airplay/ap_config.h).
EAC_VER=2.6.2
EAC_SHA256=6f9f06958b195bc3631cc092120ac00e21fa54594ef47c60950503f237bd809e
EAC_DIR="$ARDUINO_DIRECTORIES_USER/libraries/esp_audio_codec"
if grep -qx "version=$EAC_VER" "$EAC_DIR/library.properties" 2>/dev/null; then
  echo "lib esp_audio_codec $EAC_VER already installed"
else
  tmp="$(mktemp -d)"
  curl -fsSL -o "$tmp/eac.zip" \
    "https://components-file.espressif.com/components/espressif/esp_audio_codec/$EAC_VER/espressif__esp_audio_codec-v$EAC_VER.zip"
  echo "$EAC_SHA256  $tmp/eac.zip" | shasum -a 256 -c - >/dev/null
  mkdir -p "$tmp/x" && (cd "$tmp/x" && unzip -q ../eac.zip)
  rm -rf "$EAC_DIR" && mkdir -p "$EAC_DIR/src/esp32p4" "$EAC_DIR/src/esp32s3"
  find "$tmp/x/include" -name '*.h' -exec cp {} "$EAC_DIR/src/" \;
  cp "$tmp/x/lib/esp32p4/libesp_audio_codec.a" "$EAC_DIR/src/esp32p4/"
  cp "$tmp/x/lib/esp32s3/libesp_audio_codec.a" "$EAC_DIR/src/esp32s3/"
  cp "$tmp/x/LICENSE" "$EAC_DIR/LICENSE"
  cat > "$EAC_DIR/library.properties" <<EOF
name=esp_audio_codec
version=$EAC_VER
author=Espressif Systems
maintainer=openhomehub setup_toolchain.sh
sentence=Espressif audio decoders (prebuilt), repackaged from the ESP component registry.
paragraph=Licence: Espressif Modified MIT (LICENSE), for use with Espressif chips only.
category=Signal Input/Output
url=https://components.espressif.com/components/espressif/esp_audio_codec
architectures=esp32
precompiled=true
ldflags=-lesp_audio_codec
EOF
  rm -rf "$tmp"
  echo "lib esp_audio_codec $EAC_VER installed (precompiled)"
fi

echo
arduino-cli core list
arduino-cli lib list
