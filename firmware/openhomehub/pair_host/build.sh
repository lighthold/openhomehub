#!/usr/bin/env bash
# Host (macOS/Linux) test of the device's side of pairing (../cpace.h, ../pair_proto.h) and of the relay identity
# check: CPace against the draft's test vectors, and a pairing run against shares, tags and signatures made by the
# relay's own code (relay/src/pairing.ts, run by vectors.ts with a throwaway key).
#   ./build.sh
# Needs Node 24 with the relay's packages (cd relay && npm ci) and libsodium 1.0.18 or newer (brew install libsodium;
# pkg-config finds it).
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="$HERE/out"; mkdir -p "$OUT"
CC="${CC:-clang}"
SODIUM_CFLAGS=$(pkg-config --cflags libsodium 2>/dev/null || echo "-I/opt/homebrew/include")
SODIUM_LIBS=$(pkg-config --libs libsodium 2>/dev/null || echo "-L/opt/homebrew/lib -lsodium")
if [ ! -d "$HERE/../../../relay/node_modules/@noble/curves" ]; then
  echo "pair_host: run npm ci in relay/ first (vectors.ts uses the relay's @noble/curves)" >&2; exit 2
fi
node "$HERE/vectors.ts" > "$OUT/vectors.txt"
# shellcheck disable=SC2086
"$CC" -std=c11 -O1 -Wall -Wextra -Werror -I"$HERE/.." $SODIUM_CFLAGS "$HERE/test_pair.c" $SODIUM_LIBS -o "$OUT/test_pair"
"$OUT/test_pair" "$OUT/vectors.txt"
