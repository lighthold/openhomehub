#!/usr/bin/env bash
# Host (macOS/Linux) test of the firmware's relay screens (../screens.h): the limits, the UTF-8 cuts and the store that
# keeps what the relay sends, whatever arrives.
#   ./build.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="$HERE/out"; mkdir -p "$OUT"
"${CXX:-clang++}" -std=c++17 -O1 -Wall -Wextra -Werror -I"$HERE/.." "$HERE/test_screens.cpp" -o "$OUT/test_screens"
"$OUT/test_screens"
