#!/usr/bin/env bash
# Generates the LVGL UI fonts, firmware/openhomehub/fonts/{large,mid,mini}/ui_font_{small,medium,clock}.c, from the vendored
# OpenMono SemiCondensed Medium (tools/fonts/openmono, SIL OFL 1.1) with lv_font_conv (pinned, run through npx).
# 4 bpp, no kerning (OpenMono is monospaced), and only the glyphs the UI can draw: printable ASCII, Latin-1 (umlauts,
# ß, the degree sign) and typographic dashes, quotes, ellipsis and euro for the text fonts; for the clock digits, ':'
# and ".,+-%" (the time, and the big number of a relay screen: firmware ui_screens.cpp).
# large: the P4 boards (orb, cube; 720-800 px). mid: the orb mini (360 px). mini: the cube mini (240 px). ui_fonts.c
# picks the set per board.
# Usage: tools/make_ui_fonts.sh   (needs Node; rerun after changing a size or a range)
set -euo pipefail
cd "$(dirname "$0")/.."
LV_FONT_CONV="lv_font_conv@1.5.3"
TTF="tools/fonts/openmono/OpenMono-SemiCondensedMedium.ttf"
OUT="firmware/openhomehub/fonts"
TEXT="0x20-0x7E,0xA0-0xFF,0x2013-0x2014,0x2018-0x201E,0x2026,0x20AC"
CLOCK="0123456789:.,+-%"

gen() {   # set name px glyph-args...
  local set="$1" name="$2" px="$3"; shift 3
  mkdir -p "$OUT/$set"
  npx --yes "$LV_FONT_CONV" --font "$TTF" "$@" --size "$px" --bpp 4 --no-compress --no-kerning --format lvgl \
    --lv-font-name "$name" -o "$OUT/$set/$name.c"
  # Prefix the file's static names (glyph_bitmap, cmaps, ...) with the font name: ui_fonts.c includes all three fonts
  # in one translation unit. Struct fields (.glyph_bitmap = ...) keep their names.
  perl -pi -e "s/(?<![.\w])(glyph_bitmap|glyph_dsc|unicode_list_\d+|cmaps|font_dsc|cache)\b/${name}_\$1/g" "$OUT/$set/$name.c"
  echo "$OUT/$set/$name.c: $px px, $(wc -c < "$OUT/$set/$name.c" | tr -d ' ') bytes of source"
}
gen large ui_font_small 40 -r "$TEXT"      # date, weather, Matter card
gen large ui_font_medium 46 -r "$TEXT"     # status line, Wi-Fi setup, Matter code
gen large ui_font_clock 120 --symbols "$CLOCK"
gen mid ui_font_small 18 -r "$TEXT"
gen mid ui_font_medium 21 -r "$TEXT"
gen mid ui_font_clock 54 --symbols "$CLOCK"
gen mini ui_font_small 14 -r "$TEXT"
gen mini ui_font_medium 16 -r "$TEXT"
gen mini ui_font_clock 40 --symbols "$CLOCK"
