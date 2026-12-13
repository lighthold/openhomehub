#!/usr/bin/env bash
# Build the H2 radio with the P4 build's ESP-IDF pin so the two ends of the Spinel link stay in sync.
set -euo pipefail

idf=a45de8ccca14543ede6e6342f1e16931a9c601ac
: "${IDF_PATH:?Activate ESP-IDF with its export.sh first}"
if [[ $(git -C "$IDF_PATH" rev-parse HEAD) != "$idf" ]] ||
   [[ $(git -C "$IDF_PATH/components/openthread/openthread" rev-parse HEAD) != "$(git -C "$IDF_PATH" rev-parse HEAD:components/openthread/openthread)" ]]; then
  echo "Expected ESP-IDF $idf with its OpenThread submodule. See firmware/h2/README.md." >&2
  exit 1
fi

out="$(cd "$(dirname "$0")/.." && pwd)/build/h2"
mkdir -p "$out"
work=$(mktemp -d "$out/build.XXXXXX")
trap 'rm -rf "$work"' EXIT
cd "$work"
example=examples/openthread/ot_rcp
git -C "$IDF_PATH" archive "$idf:$example" CMakeLists.txt main sdkconfig.defaults partitions.csv | tar xf -

# The example manifest also downloads console and external coexistence helpers. Neither is used on this four-wire link.
export IDF_COMPONENT_MANAGER=0 IDF_TARGET=esp32h2
# OpenThread puts the CMake timestamp in its version string even in reproducible builds.
SOURCE_DATE_EPOCH=$(git -C "$IDF_PATH" log -1 --format=%ct "$idf")
export SOURCE_DATE_EPOCH
cat > main/CMakeLists.txt <<'CMAKE'
idf_component_register(SRCS "esp_ot_rcp.c" INCLUDE_DIRS "." PRIV_REQUIRES openthread nvs_flash esp_event)
CMAKE
sed -i.bak '/^CONFIG_BOOTLOADER_LOG_LEVEL_ERROR=y$/d' sdkconfig.defaults
cat >> sdkconfig.defaults <<'CONFIG'

CONFIG_OPENTHREAD_RCP_UART=y
CONFIG_OPENTHREAD_UART_PIN_MANUAL=y
CONFIG_OPENTHREAD_UART_RX_PIN=23
CONFIG_OPENTHREAD_UART_TX_PIN=24
CONFIG_ESP_CONSOLE_NONE=y
CONFIG_BOOTLOADER_LOG_LEVEL_NONE=y
CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y
CONFIG_APP_REPRODUCIBLE_BUILD=y
CONFIG
idf.py -D SDKCONFIG_DEFAULTS=sdkconfig.defaults build merge-bin
for option in IDF_TARGET_ESP32H2=y OPENTHREAD_RADIO=y OPENTHREAD_RCP_UART=y OPENTHREAD_UART_PIN_MANUAL=y \
              OPENTHREAD_UART_RX_PIN=23 OPENTHREAD_UART_TX_PIN=24 ESP_CONSOLE_NONE=y ESPTOOLPY_FLASHSIZE_4MB=y \
              BOOTLOADER_LOG_LEVEL_NONE=y LOG_DEFAULT_LEVEL_NONE=y APP_REPRODUCIBLE_BUILD=y; do
  grep -Fxq "CONFIG_$option" sdkconfig || { echo "Missing CONFIG_$option" >&2; exit 1; }
done
mv build/merged-binary.bin "$out/openhomehub-h2.bin"
echo "H2 radio image: $out/openhomehub-h2.bin (flash at 0x0)"
