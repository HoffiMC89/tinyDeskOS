#!/bin/zsh
# Regenerates tinyDeskOS's fonts and logo as LVGL C sources.
#
#   tools/make_assets.sh          the public set, from the open fonts in firmware/assets/fonts
#                                 (Inter and Source Serif 4, SIL Open Font License; Roboto Mono, Apache 2.0)
#                                 and firmware/assets/logo.svg, into firmware/main/assets/
#   tools/make_assets.sh owner    this display's own set, from the font files and logo in
#                                 owner/brand/, into owner/assets/ (private, never published).
#                                 owner/brand/fonts.txt names them: serif_light, serif, text,
#                                 text_medium, bold and logo, one "name file" per line.
set -e
HERE="${0:A:h}"; ROOT="$HERE/.."
if [[ "$1" == owner ]]; then
  A="$ROOT/owner/brand"; OUT="$ROOT/owner/assets"
  typeset -A F; while read -r k v; do [[ -n "$k" && "$k" != \#* ]] && F[$k]="$v"; done < "$A/fonts.txt"
else
  A="$ROOT/firmware/assets/fonts"; OUT="$ROOT/firmware/main/assets"
  typeset -A F; F=(serif_light SourceSerif4-Light.ttf serif SourceSerif4-Regular.ttf text Inter-Regular.ttf
                   text_medium Inter-Medium.ttf bold Inter-SemiBold.ttf logo ../logo.svg)
fi
mkdir -p "$OUT"
TXT="0x20-0x7E,0xA1-0xFF,0x2013,0x2014,0x2026"
NUM="0x20,0x24,0x25,0x2B-0x3A,0x4B,0x4D,0x6B,0xB0,0x2212"
font() { # name file size range
  npx -y lv_font_conv@1.5.3 --font "$2" -r "$4" --size "$3" --bpp 4 --format lvgl \
      --lv-include lvgl.h --lv-font-name "$1" --no-compress -o "$OUT/$1.c" >/dev/null
  echo "$1"
}
font font_clock_220 "$A/$F[serif_light]" 220 0x30-0x3A
font font_clock_120 "$A/$F[serif_light]" 120 0x2D,0x30-0x3A,0xB0
font font_title_40  "$A/$F[serif]"       40  $TXT
font font_title_32  "$A/$F[serif]"       32  $TXT
font font_num_56    "$A/$F[serif]"       56  $NUM
font font_num_40    "$A/$F[serif]"       40  $NUM
font font_text_16   "$A/$F[text]"        16  $TXT
font font_text_20   "$A/$F[text]"        20  $TXT
font font_text_28   "$A/$F[text]"        28  $TXT
font font_text_18   "$A/$F[text_medium]" 18  $TXT
font font_text_24   "$A/$F[text_medium]" 24  $TXT
font font_bold_20   "$A/$F[bold]"        20  $TXT
font font_bold_24   "$A/$F[bold]"        24  $TXT
font font_bold_28   "$A/$F[bold]"        28  $TXT
python3 "$HERE/svg_to_lvgl_a8.py" "$A/$F[logo]" 30 img_logo_30 "$OUT/img_logo_30.c"
if [[ "$1" != owner ]]; then
  M="$ROOT/firmware/assets/fonts/RobotoMono-Medium.ttf"
  font font_mono_16 "$M" 16 $TXT
  font font_mono_13 "$M" 13 $TXT
  python3 "$HERE/make_icons.py"
fi
