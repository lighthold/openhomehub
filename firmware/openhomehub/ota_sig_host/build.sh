#!/usr/bin/env bash
# Host (macOS/Linux) test of the firmware's OTA signature check (../ota_sig.h) against signatures made by the owner's
# signing script (relay/scripts/ota-sign.ts), with throwaway keys in a temporary folder (never your real key).
#   ./build.sh
# Needs Node 24 and libsodium (brew install libsodium; pkg-config finds it).
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SIGN="$HERE/../../../relay/scripts/ota-sign.ts"
OUT="$HERE/out"; mkdir -p "$OUT"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
CC="${CC:-clang}"
SODIUM_CFLAGS=$(pkg-config --cflags libsodium 2>/dev/null || echo "-I/opt/homebrew/include")
SODIUM_LIBS=$(pkg-config --libs libsodium 2>/dev/null || echo "-L/opt/homebrew/lib -lsodium")
head -c 300000 /dev/urandom > "$T/image.bin"
# Throwaway OTA and wake-model keys: never the real ones in ~/.config/openhomehub.
export OPENHOMEHUB_WAKE_KEY="$T/key/wake.key"
OPENHOMEHUB_OTA_KEY="$T/key/ota.key" node "$SIGN" header "$T/ota_pubkey.h" 2>/dev/null
SIG=$(OPENHOMEHUB_OTA_KEY="$T/key/ota.key" node "$SIGN" sign "$T/image.bin" cube-mini 0.9)
LEGACY=$(OPENHOMEHUB_OTA_KEY="$T/key/ota.key" node "$SIGN" sign --legacy "$T/image.bin" cube-mini 0.9)
OPENHOMEHUB_OTA_KEY="$T/other/ota.key" node "$SIGN" header "$T/other.h" 2>/dev/null
OTHER=$(OPENHOMEHUB_OTA_KEY="$T/other/ota.key" node "$SIGN" sign "$T/image.bin" cube-mini 0.9)
# The other key also stands in for the project's release key (a generic image trusts both); a third signs nothing trusted.
OTHER_PUB=$(OPENHOMEHUB_OTA_KEY="$T/other/ota.key" node "$SIGN" pubkey)
OPENHOMEHUB_OTA_KEY="$T/third/ota.key" node "$SIGN" header "$T/third.h" 2>/dev/null
THIRD=$(OPENHOMEHUB_OTA_KEY="$T/third/ota.key" node "$SIGN" sign "$T/image.bin" cube-mini 0.9)
# shellcheck disable=SC2086
"$CC" -std=c11 -O2 -Wall -Wextra -Werror -I"$T" $SODIUM_CFLAGS "$HERE/test_ota_sig.c" $SODIUM_LIBS -o "$OUT/test_ota_sig"
"$OUT/test_ota_sig" "$T/image.bin" "$SIG" "$OTHER" cube-mini 0.9 "$LEGACY" "$OTHER_PUB" "$THIRD"
