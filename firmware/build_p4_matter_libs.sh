#!/usr/bin/env bash
# Matter on the P4 boards (orb, cube). The esp32 core's precompiled ESP32-P4 libraries leave esp-matter out
# (esp32-arduino-lib-builder main/idf_component.yml: esp_matter "if: target not in [esp32c2, esp32p4, esp32c61]"),
# although Espressif's SDK for Matter supports the P4 with an ESP32-C6 over ESP-Hosted, BLE included
# (https://docs.espressif.com/projects/esp-matter/en/latest/esp32p4/developing.html). This rebuilds the core's
# ESP32-P4 libraries the way Espressif builds them, with esp-matter added, and installs them into this project's
# arduino-cli home (firmware/.arduino) in place of the stock ones. The stock folder is kept next to it as
# <version>.stock: `./build_p4_matter_libs.sh --restore` puts it back.
#
# Pinned to what core 3.3.13 was built from (esp32p4-libs/3.3.13/versions.txt): lib-builder c26041d, ESP-IDF
# release/v5.5 a45de8ccca1, and every component at the version listed there (ESP-Hosted 2.13.1 above all: the C6
# must run the host's major.minor). arduino-esp32 is the 3.3.13 release tag: the libraries were built from
# idf-release/v5.5 65d29ddf3, a branch that no longer exists. esp-matter is 1.5.1, as in the core's ESP32-S3 libraries. Needs Docker (Espressif's lib-builder image, built from its Dockerfile), about 25 GB of
# disk and 30-90 minutes. docs/matter.md has the details.
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/arduino_env.sh"

LB_DIR="${LIB_BUILDER_DIR:-$FW_DIR/.lib-builder}"   # CI puts it on the runner's big disk
LB_REPO="https://github.com/espressif/esp32-arduino-lib-builder.git"
LB_COMMIT="c26041d"
IDF_COMMIT="a45de8ccca1"
AR_COMMIT="3.3.13"
ESP_MATTER_VERSION="1.5.1"
# esp_matter from the registry, unpacked as a local component: every published version (up to 1.6.1) requires
# esp_wifi_remote ^0.7 on the P4, but core 3.3.13 is built with esp_wifi_remote 1.6.5 / esp_hosted 2.13.1 (and the
# C6 firmware matches those). connectedhomeip only calls the esp_hosted v2 API, so p4_matter_patch.py relaxes that one
# constraint in the local copy.
ESP_MATTER_ZIP="https://components-file.espressif.com/components/espressif/esp_matter/$ESP_MATTER_VERSION/espressif__esp_matter-v$ESP_MATTER_VERSION.zip"
ESP_MATTER_SHA256="c17ab99cefb694dc5629043cbf9f7bec0ceae97a9c037af4a4f9e03f206adb88"
LIBS="$ARDUINO_DIRECTORIES_DATA/packages/esp32/tools/esp32p4-libs/$ESP32_CORE_VERSION"
STOCK="$LIBS.stock"
IMAGE="openhomehub-esp32-lib-builder"

if [ "${1:-}" = "--restore" ]; then
  [ -d "$STOCK" ] || { echo "no $STOCK: the stock libraries are in place" >&2; exit 1; }
  rm -rf "$LIBS" && mv "$STOCK" "$LIBS" && echo "restored the stock ESP32-P4 libraries"; exit 0
fi
[ -d "$LIBS" ] || { echo "no $LIBS: run ./setup_toolchain.sh first" >&2; exit 1; }
command -v docker >/dev/null && docker info >/dev/null 2>&1 || { echo "Docker is not running" >&2; exit 1; }
# The stock versions.txt is the pin list; take it from the backup once the stock folder has been replaced.
VERSIONS="$LIBS/versions.txt"; [ -d "$STOCK" ] && VERSIONS="$STOCK/versions.txt"

[ -d "$LB_DIR/.git" ] || git clone "$LB_REPO" "$LB_DIR"
git -C "$LB_DIR" fetch -q origin
git -C "$LB_DIR" checkout -q -f "$LB_COMMIT"
git -C "$LB_DIR" clean -q -fd -- main configs tools   # drop an earlier run's patches (keeps esp-idf, components, out)
if [ ! -d "$LB_DIR/components/arduino/.git" ]; then
  git clone -q https://github.com/espressif/arduino-esp32.git "$LB_DIR/components/arduino"
fi
git -C "$LB_DIR/components/arduino" fetch -q origin "refs/tags/$AR_COMMIT:refs/tags/$AR_COMMIT"
ZIP="$LB_DIR/.cache/esp_matter-$ESP_MATTER_VERSION.zip"
mkdir -p "$LB_DIR/.cache"
[ -f "$ZIP" ] || curl -sSfL -o "$ZIP" "$ESP_MATTER_ZIP"
echo "$ESP_MATTER_SHA256  $ZIP" | shasum -a 256 -c - >/dev/null || { echo "esp_matter zip checksum mismatch" >&2; rm -f "$ZIP"; exit 1; }
rm -rf "$LB_DIR/components/espressif__esp_matter" && unzip -q "$ZIP" -d "$LB_DIR/components/espressif__esp_matter"
cp "$VERSIONS" "$LB_DIR/pinned_versions.txt"
python3 -I "$FW_DIR/p4_matter_patch.py" "$LB_DIR" "$ESP_MATTER_VERSION"

# On incremental builds copy-libs skips duplicate-name archives if its previous renamed copies still exist.
rm -f "$LB_DIR/build/esp-idf/esp_driver_sdm/libesp_driver_sdm_2.a" \
      "$LB_DIR/build/esp-idf/mbedtls/mbedtls/library/libmbedtls_2.a"
docker build -q -t "$IMAGE" "$LB_DIR/tools/docker" >/dev/null
mkdir -p "$LB_DIR/.home"   # the container's HOME: git config --global cannot lock a .gitconfig in a missing folder
# As Espressif's CI: build.sh -t <target>, with the IDF commit pinned; install-arduino.sh (patched) checks out
# AR_COMMIT. Runs as the host user so the files in .lib-builder stay ours.
# protocol.version=0: GitHub answers the container's git 2.43 protocol-v2 fetch POSTs with 401 ("could not read Username").
docker run --rm -v "$LB_DIR:/lb" -w /lb -e AR_COMMIT="$AR_COMMIT" -e HOME=/lb/.home -e IDF_TOOLS_PATH=/lb/.espressif -e LIBBUILDER_GIT_SAFE_DIR='*' \
  -e GIT_CONFIG_COUNT=1 -e GIT_CONFIG_KEY_0=protocol.version -e GIT_CONFIG_VALUE_0=0 \
  --user "$(id -u):$(id -g)" "$IMAGE" ./build.sh -t esp32p4 -i "$IDF_COMMIT" -A release/v3.3.x

OUT="$LB_DIR/out/tools/esp32-arduino-libs/esp32p4"
for option in ESP_MATTER_ENABLE_DATA_MODEL ESP_MATTER_CONTROLLER_ENABLE OPENTHREAD_BORDER_ROUTER \
              OPENTHREAD_PLATFORM_MSGPOOL_MANAGEMENT LWIP_IPV6_FORWARD; do
  grep -Fxq "CONFIG_$option=y" "$OUT/sdkconfig" || { echo "ERROR: missing CONFIG_$option in P4 build" >&2; exit 1; }
done
for archive in libesp_driver_sdm_2.a libmbedtls_2.a libopenthread_br.a; do
  [ -s "$OUT/lib/$archive" ] || { echo "ERROR: missing $archive in P4 build" >&2; exit 1; }
done
[ -d "$STOCK" ] || mv "$LIBS" "$STOCK"
rm -rf "$LIBS"; cp -R "$OUT" "$LIBS"
cp "$OUT/../versions.txt" "$LIBS/versions.txt"   # lib-builder writes one for all targets; the core keeps one per chip
echo "installed Matter-enabled ESP32-P4 libraries into $LIBS (stock kept in $STOCK)"
grep -E 'esp-idf|arduino|esp_matter|esp_hosted' "$LIBS/versions.txt" || true
