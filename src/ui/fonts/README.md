# UI fonts

Generated from DejaVu Sans and DejaVu Sans Bold by `scripts/gen_fonts.sh`:

- `ui_font_12.c`, `ui_font_14.c`, `ui_font_18.c`, `ui_font_28.c` — regular
  sizes for labels, values and headings;
- `ui_font_14_bold.c` — version label in the top panel;
- `ui_font_16_bold.c` — Transmission download speed on the network dashboard;
- `ui_font_18_bold.c` — bold 18 px variant with the same glyph set;
- `ui_font_100_bold.c` — large clock font (digits, `:`, `-`, space only).

The regular and bold UI fonts cover Latin, Cyrillic and the punctuation/symbols
used by the dashboard, including the `↑`/`↓` arrows and `%`.

Source fonts:

- `/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf`
- `/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf`

Generator: `lv_font_conv` 1.5.3 (Node.js)

## Regenerate

From the repository root:

```sh
export PATH="$HOME/.local/bin:$PATH"
scripts/gen_fonts.sh
```

The script is the source of truth for sizes and glyph ranges. The resulting
`.c` files are committed so normal firmware/preview builds do not need Node.js.
`fonts.h` declares the fonts for C and C++ translation units.

## License

The fonts are derived from DejaVu Sans, which is based on Bitstream Vera.

Copyright (c) 2003 by Bitstream, Inc. All Rights Reserved.
Bitstream Vera is a trademark of Bitstream, Inc.
DejaVu changes are in public domain.

Permission is hereby granted, free of charge, to any person obtaining a copy of
the fonts accompanying this license ("Fonts") and associated documentation
files (the "Font Software"), to reproduce and distribute the Font Software,
including without limitation the rights to use, copy, merge, publish,
distribute, and/or sell copies of the Font Software, and to permit persons to
whom the Font Software is furnished to do so, subject to the following
conditions:

The above copyright and trademark notices and this permission notice shall be
included in all copies of one or more of the Font Software typefaces.

The Font Software may be modified, altered, or added to, and in particular the
designs of glyphs or characters in the Fonts may be modified and additional
glyphs or characters may be added to the Fonts, only if the fonts are renamed to
names not containing either the words "Bitstream" or the word "Vera".

This License becomes null and void to the extent applicable to Fonts or Font
Software that has been modified and is distributed under the "Bitstream Vera"
names.

The Font Software may be sold as part of a larger software package but no copy
of one or more of the Font Software typefaces may be sold by itself.

THE FONT SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO ANY WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT OF COPYRIGHT, PATENT,
TRADEMARK, OR OTHER RIGHT. IN NO EVENT SHALL BITSTREAM OR THE GNOME FOUNDATION
BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, INCLUDING ANY GENERAL,
SPECIAL, INDIRECT, INCIDENTAL, OR CONSEQUENTIAL DAMAGES, WHETHER IN AN ACTION
OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF THE USE OR INABILITY TO USE
THE FONT SOFTWARE OR FROM OTHER DEALINGS IN THE FONT SOFTWARE.

Except as contained in this notice, the names of Gnome, the Gnome Foundation,
and Bitstream Inc., shall not be used in advertising or otherwise to promote
the sale, use or other dealings in this Font Software without prior written
authorization from the Gnome Foundation or Bitstream Inc., respectively. For
further information, contact: fonts at gnome dot org.
