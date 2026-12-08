#!/usr/bin/env bash
# Host (macOS/Linux) test of the firmware's cancel gate (../cancel_gate.h): which relay messages a device still acts on
# after it cancelled a turn, replayed against the message orders the relay produces (relay/src/device.ts).
#   ./build.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="$HERE/out"; mkdir -p "$OUT"
"${CXX:-clang++}" -std=c++17 -O1 -Wall -Wextra -Werror -I"$HERE/.." "$HERE/test_cancel_gate.cpp" -o "$OUT/test_cancel_gate"
"$OUT/test_cancel_gate"
