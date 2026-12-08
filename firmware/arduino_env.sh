# Sourced by setup_toolchain.sh and build.sh: pinned versions and a project-local arduino-cli home.
# Everything arduino-cli downloads (esp32 core, toolchains, libraries) lives in firmware/.arduino (git-ignored), so the
# pinned libraries and the ESP_TF patch never touch, or depend on, a global ~/Library/Arduino15 or ~/Documents/Arduino.
# Override the location with ARDUINO_HOME=/some/dir.

FW_DIR="$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" && pwd)"
SKETCH_DIR="$FW_DIR/openhomehub"
ARDUINO_HOME="${ARDUINO_HOME:-$FW_DIR/.arduino}"

# Pinned versions. The core is the newest 3.3.x patch release (2026-11-17); 4.x changes the esp-sr / I2S APIs.
ESP32_CORE_VERSION="3.3.13"
ESP32_INDEX_URL="https://espressif.github.io/arduino-esp32/package_esp32_index.json"
LIBS=(
  "lvgl@9.3.0"
  "ArduinoJson@7.4.3"
  "WebSockets@2.7.2"     # links2004/arduinoWebSockets
  "ESP_TF@2.1.2"         # TFLite Micro: the wake-word engine (wake_tflm.cpp)
)

# Which device to build (BOARD=orb|cube|orb-mini|cube-mini; firmware/openhomehub/board_*.h). The two big ones run on
# Waveshare ESP32-P4 boards, the two minis on a Waveshare ESP32-S3-CAM.
BOARD="${BOARD:-orb}"
case "$BOARD" in
  orb|cube) CHIP=p4 ;;
  orb-mini|cube-mini) CHIP=s3 ;;
  *) echo "unknown BOARD=$BOARD (orb, cube, orb-mini, cube-mini)" >&2; return 1 2>/dev/null || exit 1 ;;
esac
BOARD_DEFINE="BOARD_$(echo "$BOARD" | tr 'a-z-' 'A-Z_')"

# P4 boards (Waveshare ESP32-P4-WIFI6-Touch-LCD-3.4C and -4B): ESP32-P4 silicon v3.x (ChipVariant=postv3, 400 MHz),
# 32 MB PSRAM and QIO flash, USB Serial/JTAG as Serial (the "USB" Type-C port). PartitionScheme=custom takes the
# sketch's partitions.csv, which build.sh copies from partitions_$CHIP.csv. Same options as Waveshare's CI build
# (examples/arduino/README.md) apart from the partition table. A board with pre-v3 silicon (the boot log says "chip
# revision: v1.x") needs CHIP_VARIANT=prev3 ./build.sh, and that image does not run on v3 chips (nor the reverse).
CHIP_VARIANT="${CHIP_VARIANT:-postv3}"
if [ "$CHIP" = p4 ]; then
  FQBN="esp32:esp32:esp32p4:ChipVariant=$CHIP_VARIANT,PSRAM=enabled,FlashSize=32M,FlashMode=qio,FlashFreq=80,PartitionScheme=custom,USBMode=hwcdc,CDCOnBoot=cdc"
else
  # Waveshare ESP32-S3-CAM: ESP32-S3R8 (8 MB octal PSRAM in the chip), 16 MB QSPI flash, native USB (Serial/JTAG) as
  # Serial. The core has no entry for this board, so it builds as the generic ESP32-S3 module with these options
  # (boards.txt, esp32s3.menu.*); PartitionScheme=custom takes the sketch's partitions.csv, as on the P4.
  FQBN="esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,FlashMode=qio,PartitionScheme=custom,USBMode=hwcdc,CDCOnBoot=cdc"
fi

export ARDUINO_DIRECTORIES_DATA="$ARDUINO_HOME/data"
export ARDUINO_DIRECTORIES_DOWNLOADS="$ARDUINO_HOME/staging"
export ARDUINO_DIRECTORIES_USER="$ARDUINO_HOME/user"
export ARDUINO_BOARD_MANAGER_ADDITIONAL_URLS="$ESP32_INDEX_URL"
export ARDUINO_UPDATER_ENABLE_NOTIFICATION=false
