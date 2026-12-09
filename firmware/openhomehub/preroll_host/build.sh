#!/usr/bin/env bash
# Host (macOS/Linux) test of the firmware's pre-roll pieces (../preroll.h): the microphone ring a wake-word turn starts
# with, and where the firing model's score began to rise.
#   ./build.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="$HERE/out"; mkdir -p "$OUT"
"${CXX:-clang++}" -std=c++17 -O1 -Wall -Wextra -Werror -I"$HERE/.." "$HERE/test_preroll.cpp" -o "$OUT/test_preroll"
"$OUT/test_preroll"
