#!/usr/bin/env bash
# Host (macOS/Linux) tests of the speaker processing (../speaker_dsp.cpp), the same code the P4 firmware runs.
#   ./build.sh          build and run the tests (frequency responses, limiters, excursion, stability, CPU time)
#   ./build.sh report   also print the response tables of every profile (docs/sound.md was written from them)
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="$HERE/out"
mkdir -p "$OUT"
CXX="${CXX:-clang++}"
"$CXX" -std=c++17 -O2 -g -Wall -Wextra -Wno-unused-parameter -I"$HERE/.." \
  "$HERE/test_speaker_dsp.cpp" "$HERE/../speaker_dsp.cpp" -o "$OUT/test_speaker_dsp"
"$OUT/test_speaker_dsp" "${1:-}"
