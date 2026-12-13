#!/usr/bin/env bash
# Run the alarm command and persistence tests without a board or NVS.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="$HERE/out"; mkdir -p "$OUT"
"${CXX:-clang++}" -std=c++17 -O1 -Wall -Wextra -Werror -I"$HERE/.." "$HERE/test_controls.cpp" -o "$OUT/test_controls"
"$OUT/test_controls"
