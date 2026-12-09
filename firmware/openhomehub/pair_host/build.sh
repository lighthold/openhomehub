#!/usr/bin/env bash
# Host (macOS/Linux) test of the device's side of pairing and of the relay identity check (../pair_proto.h) against
# tags and signatures made by the relay's own code (relay/src/pairing.ts, run by vectors.ts with a throwaway key).
#   ./build.sh
# Needs Node 24 and libsodium (brew install libsodium; pkg-config finds it).
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="$HERE/out"; mkdir -p "$OUT"
CC="${CC:-clang}"
SODIUM_CFLAGS=$(pkg-config --cflags libsodium 2>/dev/null || echo "-I/opt/homebrew/include")
SODIUM_LIBS=$(pkg-config --libs libsodium 2>/dev/null || echo "-L/opt/homebrew/lib -lsodium")
node "$HERE/vectors.ts" > "$OUT/vectors.txt"
# shellcheck disable=SC2086
"$CC" -std=c11 -O1 -Wall -Wextra -Werror -I"$HERE/.." $SODIUM_CFLAGS "$HERE/test_pair.c" $SODIUM_LIBS -o "$OUT/test_pair"
"$OUT/test_pair" "$OUT/vectors.txt"
