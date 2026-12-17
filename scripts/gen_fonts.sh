#!/usr/bin/env bash
# Regenerate the UI fonts.
#
# Primary typeface: Inter (SIL OFL 1.1) with tabular figures frozen through
# pyftfeatfreeze -f tnum. Requires Node.js/npx, curl, and uv (fonttools).
# The generated .c files are committed; normal builds do not need any of this.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
export PATH="$HOME/.local/bin:$PATH"

CACHE="$ROOT/build/fonts"
mkdir -p "$CACHE"

INTER_VAR="$CACHE/InterVar.ttf"
if [ ! -f "$INTER_VAR" ]; then
  curl -fsSL --max-time 120 -o "$INTER_VAR" \
    "https://raw.githubusercontent.com/google/fonts/main/ofl/inter/Inter%5Bopsz,wght%5D.ttf"
fi

instance() {  # weight opsz name
  uvx --from fonttools fonttools varLib.instancer "$INTER_VAR" \
    wght="$1" opsz="$2" -o "$CACHE/Inter-$3-inst.ttf" >/dev/null
  uvx --from opentype-feature-freezer pyftfeatfreeze -f tnum \
    "$CACHE/Inter-$3-inst.ttf" "$CACHE/Inter-$3.ttf" >/dev/null
}

instance 500 14 MediumSmall
instance 600 14 SemiBold
instance 700 32 Bold

RANGES=(
  -r 0x20-0x7F
  -r 0x400-0x45F
  -r 0x00AB-0x00BB
  -r 0x2013-0x2014
  -r 0x2026
  -r 0xB0
  -r 0xB3
  -r 0xB7
  -r 0x2022
  -r 0x2116
  -r 0x2190-0x2193
  -r 0x25B2
  -r 0x25BC
  -r 0x2713
  -r 0x2717
  -r 0x26A0
)

gen_font() {  # font size name
  npx --yes lv_font_conv@1.5.3 \
    --font "$1" \
    --size "$2" \
    --bpp 4 \
    --format lvgl \
    --no-compress \
    --lv-include lvgl.h \
    --lv-font-name "$3" \
    "${RANGES[@]}" \
    -o "$ROOT/src/ui/fonts/$3.c.tmp"
  mv "$ROOT/src/ui/fonts/$3.c.tmp" "$ROOT/src/ui/fonts/$3.c"
}

gen_font "$CACHE/Inter-MediumSmall.ttf" 12 ui_font_12
gen_font "$CACHE/Inter-SemiBold.ttf" 12 ui_font_12_bold
gen_font "$CACHE/Inter-MediumSmall.ttf" 14 ui_font_14
gen_font "$CACHE/Inter-MediumSmall.ttf" 16 ui_font_16
gen_font "$CACHE/Inter-SemiBold.ttf" 28 ui_font_28_bold

# Hero/clock: digits and separators only (48 px also carries the degree sign
# so temperatures render as one tight string: "-3°").
gen_hero() {  # size name [extra range]
  local extra=()
  if [ -n "${3:-}" ]; then
    extra=(-r "$3")
  fi
  npx --yes lv_font_conv@1.5.3 \
    --font "$CACHE/Inter-Bold.ttf" \
    --size "$1" \
    --bpp 4 \
    --format lvgl \
    --no-compress \
    --lv-include lvgl.h \
    --lv-font-name "$2" \
    -r 0x20 \
    -r 0x2C \
    -r 0x2D \
    -r 0x2E \
    -r 0x3A \
    -r 0x30-0x39 \
    "${extra[@]}" \
    -o "$ROOT/src/ui/fonts/$2.c.tmp"
  mv "$ROOT/src/ui/fonts/$2.c.tmp" "$ROOT/src/ui/fonts/$2.c"
}
gen_hero 48 ui_font_48_bold 0xB0

# Calendar numbers: 15 px Medium / SemiBold, digits only (tnum).
gen_digits() {  # font size name
  npx --yes lv_font_conv@1.5.3 \
    --font "$1" \
    --size "$2" \
    --bpp 4 \
    --format lvgl \
    --no-compress \
    --lv-include lvgl.h \
    --lv-font-name "$3" \
    -r 0x30-0x39 \
    -o "$ROOT/src/ui/fonts/$3.c.tmp"
  mv "$ROOT/src/ui/fonts/$3.c.tmp" "$ROOT/src/ui/fonts/$3.c"
}
gen_digits "$CACHE/Inter-MediumSmall.ttf" 15 ui_font_15
gen_digits "$CACHE/Inter-SemiBold.ttf" 15 ui_font_15_bold

# Clock: 74 px Bold, digits and colon only.
npx --yes lv_font_conv@1.5.3 \
  --font "$CACHE/Inter-Bold.ttf" \
  --size 74 \
  --bpp 4 \
  --format lvgl \
  --no-compress \
  --lv-include lvgl.h \
  --lv-font-name ui_font_74_bold \
  -r 0x30-0x39 \
  -r 0x3A \
  -o "$ROOT/src/ui/fonts/ui_font_74_bold.c.tmp"
mv "$ROOT/src/ui/fonts/ui_font_74_bold.c.tmp" "$ROOT/src/ui/fonts/ui_font_74_bold.c"

# tnum gives U+002D the same advance as a digit, which leaves a visible gap
# around hyphens ("- 3", "ubuntu-24.04"). Restore a natural hyphen advance in
# every Inter font (glyph id 14 in full-charset fonts, id 2 in the 48 px hero
# font). The RMS values follow Inter's un-frozen metrics with 1px sidebearing.
python3 - "$ROOT/src/ui/fonts" <<'PY'
import os
import re
import sys

fonts_dir = sys.argv[1]
# file -> list of (glyph_id, adv_w, ofs_x)
patches = {
    "ui_font_12.c": [(14, 100, 1)],
    "ui_font_12_bold.c": [(14, 100, 1)],
    "ui_font_14.c": [(14, 116, 1)],
    "ui_font_16.c": [(14, 120, 1)],
    "ui_font_28_bold.c": [(14, 202, 2)],
    "ui_font_48_bold.c": [(3, 320, 0)],
}
for name, items in patches.items():
    path = os.path.join(fonts_dir, name)
    with open(path) as handle:
        source = handle.read()
    for glyph_id, adv_w, ofs_x in items:
        start = source.index("glyph_dsc[] = {")
        end = source.index("};", start)
        entries = list(
            re.finditer(r"\{\.bitmap_index = [^\n]*\},?", source[start:end])
        )
        if glyph_id >= len(entries):
            raise SystemExit(f"{name}: hyphen glyph not found")
        match = entries[glyph_id]
        line = match.group(0)
        new_line = re.sub(r"\.adv_w = \d+", f".adv_w = {adv_w}", line)
        new_line = re.sub(r"\.ofs_x = -?\d+", f".ofs_x = {ofs_x}", new_line)
        source = (
            source[: start + match.start()] + new_line + source[start + match.end():]
        )
    with open(path, "w") as handle:
        handle.write(source.rstrip("\n") + "\n")
PY

# Icon fallbacks missing from Inter (DejaVu Sans).
DEJAVU="/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
if [ ! -f "$DEJAVU" ]; then
  echo "DejaVuSans.ttf not found at $DEJAVU" >&2
  exit 1
fi
npx --yes lv_font_conv@1.5.3 --font "$DEJAVU" --size 28 --bpp 4 \
  --format lvgl --no-compress --lv-include lvgl.h \
  --lv-font-name ui_font_icon_28 -r 0x2699 \
  -o "$ROOT/src/ui/fonts/ui_font_icon_28.c.tmp"
mv "$ROOT/src/ui/fonts/ui_font_icon_28.c.tmp" "$ROOT/src/ui/fonts/ui_font_icon_28.c"
npx --yes lv_font_conv@1.5.3 --font "$DEJAVU" --size 42 --bpp 4 \
  --format lvgl --no-compress --lv-include lvgl.h \
  --lv-font-name ui_font_icon_42 \
  -r 0x2600 -r 0x2601 -r 0x2602 -r 0x2614 -r 0x2744 -r 0x26A1 \
  -o "$ROOT/src/ui/fonts/ui_font_icon_42.c.tmp"
mv "$ROOT/src/ui/fonts/ui_font_icon_42.c.tmp" "$ROOT/src/ui/fonts/ui_font_icon_42.c"

# lv_font_conv leaves an extra blank line at EOF and embeds absolute host paths
# in its `Opts:` comment. Strip that line and keep the generated files portable.
python3 - "$ROOT/src/ui/fonts" <<'PY'
import pathlib
import sys

replacement = " * Generated by scripts/gen_fonts.sh (options are defined there).\n"
for path in pathlib.Path(sys.argv[1]).glob("*.c"):
    text = path.read_text()
    lines = []
    for line in text.splitlines(keepends=True):
        lines.append(replacement if line.startswith(" * Opts:") else line)
    clean = "".join(lines).rstrip("\n") + "\n"
    if clean != text:
        path.write_text(clean)
PY

echo "Fonts regenerated in src/ui/fonts/"
