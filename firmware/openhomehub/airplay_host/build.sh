#!/usr/bin/env bash
# Host (macOS) build of the AirPlay receiver core: unit tests and a receiver you can play to from a Mac or iPhone.
#   ./build.sh test        build and run the unit tests (SPEC Appendix A vectors, our ALAC decoder against FFmpeg,
#                          loopback session test)
#   ./build.sh sanitize    the ALAC decoder tests and a long fuzz run under AddressSanitizer + UBSan
#   ./build.sh receiver    build ./out/airplay_receiver (run it, then pick "<name>" as AirPlay speaker)
#   ./build.sh             test and receiver
# Needs: Xcode command line tools, libsodium and FFmpeg (brew install libsodium ffmpeg). FFmpeg's libavcodec is only
# for the tests: it encodes the ALAC test streams and cross-checks our decoder (engine/alac_decoder.cpp), which is
# what the receiver and the firmware use. mbedTLS 3.6.7 (the version in the Arduino-ESP32 core 3.3.13) is downloaded
# once into .deps/ and built there (git-ignored).
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SKETCH="$(cd "$HERE/.." && pwd)"
SRC="$SKETCH/src/airplay"
DEPS="$HERE/.deps"
OUT="$HERE/out"
MBEDTLS_VER=3.6.7
MBEDTLS_SHA256=a7e8bcbec0e6f761b4af24f25677626b35f762f68eef79c08677a363212d11f6
mkdir -p "$DEPS" "$OUT"

SODIUM_PREFIX="$(brew --prefix libsodium 2>/dev/null || true)"
[ -n "$SODIUM_PREFIX" ] && [ -f "$SODIUM_PREFIX/include/sodium.h" ] || { echo "libsodium missing: brew install libsodium" >&2; exit 1; }
FF_PREFIX="$(brew --prefix ffmpeg 2>/dev/null || true)"
[ -n "$FF_PREFIX" ] && [ -f "$FF_PREFIX/include/libavcodec/avcodec.h" ] || { echo "FFmpeg missing: brew install ffmpeg" >&2; exit 1; }

# ---- mbedTLS (crypto part only) ----
MBED="$DEPS/mbedtls-$MBEDTLS_VER"
if [ ! -f "$MBED/libmbedcrypto.a" ]; then
  if [ ! -d "$MBED" ]; then
    curl -fsSL -o "$DEPS/mbedtls.tar.bz2" \
      "https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-$MBEDTLS_VER/mbedtls-$MBEDTLS_VER.tar.bz2"
    echo "$MBEDTLS_SHA256  $DEPS/mbedtls.tar.bz2" | shasum -a 256 -c - >/dev/null
    tar xjf "$DEPS/mbedtls.tar.bz2" -C "$DEPS"
  fi
  echo "building mbedTLS $MBEDTLS_VER (once)"
  mkdir -p "$MBED/obj"
  # Parallel compile of library/*.c (only the crypto objects end up used).
  export MBED
  printf '%s\n' "$MBED"/library/*.c | xargs -P 8 -n 1 sh -c \
    'clang -O2 -c -I"$MBED/include" -I"$MBED/library" "$1" -o "$MBED/obj/$(basename "$1" .c).o"' _
  ar rcs "$MBED/libmbedcrypto.a" "$MBED"/obj/*.o
fi

CXX="clang++ -std=c++17 -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare"
INC=(-I"$SRC" -I"$MBED/include" -I"$SODIUM_PREFIX/include" -I"$FF_PREFIX/include" -I"$HERE")
LIBS=("$MBED/libmbedcrypto.a" -L"$SODIUM_PREFIX/lib" -lsodium)
FFLIBS=(-L"$FF_PREFIX/lib" -lavcodec -lavutil)
CORE=("$SRC"/core/*.cpp)
ENGINE=("$SRC"/engine/*.cpp)

build_lib() {   # compile the receiver sources once into out/obj
  mkdir -p "$OUT/obj"
  local objs=()
  for f in "${CORE[@]}" "${ENGINE[@]}"; do
    [ -f "$f" ] || continue
    local o="$OUT/obj/$(basename "$f").o"
    if [ ! -f "$o" ] || [ "$f" -nt "$o" ] || [ -n "$(find "$SRC" "$HERE" -maxdepth 3 -name '*.h' -newer "$o" -print -quit)" ]; then
      $CXX "${INC[@]}" -c "$f" -o "$o"
    fi
    objs+=("$o")
  done
  rm -f "$OUT/libairplay.a"
  ar rcs "$OUT/libairplay.a" "${objs[@]}"
}

do_test() {
  build_lib
  $CXX "${INC[@]}" -I"$HERE/test" "$HERE"/test/test_core.cpp "$OUT/libairplay.a" "${LIBS[@]}" -o "$OUT/test_core"
  echo "== core tests"; "$OUT/test_core"
  # libavcodec (ff_alac.cpp) encodes the ALAC test streams and the test sender's audio.
  $CXX "${INC[@]}" -I"$HERE/test" "$HERE"/test/test_alac.cpp "$HERE"/ff_alac.cpp "$OUT/libairplay.a" "${LIBS[@]}" \
    "${FFLIBS[@]}" -o "$OUT/test_alac"
  echo "== ALAC decoder tests"; "$OUT/test_alac"
  $CXX "${INC[@]}" -I"$HERE/test" "$HERE"/test/test_session.cpp "$HERE"/ff_alac.cpp "$OUT/libairplay.a" "${LIBS[@]}" \
    "${FFLIBS[@]}" -o "$OUT/test_session"
  echo "== loopback session tests"; "$OUT/test_session"
}

do_sanitize() {   # the decoder and its tests built with ASan + UBSan (any finding aborts), then a long fuzz run
  build_lib
  local SAN="-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer"
  $CXX $SAN "${INC[@]}" -I"$HERE/test" "$HERE"/test/test_alac.cpp "$HERE"/ff_alac.cpp "$SRC"/engine/alac_decoder.cpp \
    "$SRC"/engine/alac_cookie.cpp "${LIBS[@]}" "${FFLIBS[@]}" -o "$OUT/test_alac_san"
  echo "== ALAC decoder tests under ASan/UBSan"; ALAC_FUZZ_ITERS="${ALAC_FUZZ_ITERS:-1000000}" "$OUT/test_alac_san"
}

do_receiver() {
  build_lib
  $CXX "${INC[@]}" "$HERE"/receiver_mac.cpp "$OUT/libairplay.a" "${LIBS[@]}" \
    -framework AudioToolbox -framework CoreFoundation -o "$OUT/airplay_receiver"
  echo "built $OUT/airplay_receiver"
}

case "${1:-all}" in
  test) do_test ;;
  sanitize) do_sanitize ;;
  receiver) do_receiver ;;
  all) do_test; do_receiver ;;
  *) echo "usage: $0 [test|sanitize|receiver|all]" >&2; exit 2 ;;
esac
