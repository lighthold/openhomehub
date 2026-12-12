#!/usr/bin/env bash
# Run the codec frame and echo-reference tests without Espressif hardware.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="$HERE/out"
mkdir -p "$OUT"
"${CXX:-clang++}" -std=c++17 -O1 -Wall -Wextra -Werror -I"$HERE/.." "$HERE/test_echo.cpp" -o "$OUT/test_echo"
"$OUT/test_echo"
