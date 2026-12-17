# UI fonts

Primary typeface: **Inter** (Medium/SemiBold/Bold), SIL Open Font License 1.1
(see `OFL.txt`). Icon fallback glyphs use **DejaVu Sans**
(see `DejaVu-LICENSE.txt`). Figures are tabular: the variable font is
instanced with fonttools and the `tnum` feature is frozen with
`pyftfeatfreeze` before `lv_font_conv` runs.

| File | Use | Weight | Charset |
|---|---|---|---|
| `ui_font_12.c` | caption 12 px | Medium 500 | full UI set |
| `ui_font_12_bold.c` | badges / small emphasis | SemiBold 600 | full UI set |
| `ui_font_14.c` | weekday 14 px | Medium 500 | full UI set |
| `ui_font_15.c` | calendar numbers 15 px | Medium 500 | digits `0-9` |
| `ui_font_15_bold.c` | current day 15 px | SemiBold 600 | digits `0-9` |
| `ui_font_16.c` | body 16 px | Medium 500 | full UI set |
| `ui_font_28_bold.c` | metric 28 px | SemiBold 600 | full UI set |
| `ui_font_48_bold.c` | hero 48 px | Bold 700 | digits `0-9`, `:`, `.`, `,`, `-`, `°`, space |
| `ui_font_74_bold.c` | clock 74 px | Bold 700 | digits `0-9`, `:` |
| `ui_font_icon_28.c` | gear `⚙` (U+2699) | DejaVu Sans | single glyph fallback |
| `ui_font_icon_42.c` | weather `☀☁☂☔❄⚡` | DejaVu Sans | 42 px weather fallback |

Full UI set: Latin `0x20–0x7F`, Cyrillic `0x400–0x45F`, quotes/dashes, `°`,
`·`, `•`, `№`, arrows `←↑→↓`, triangles, `✓`, `✗`, `⚠`.

Regenerate with `scripts/gen_fonts.sh` (needs Node.js/npx, `curl`, `uv`,
`python3` for the post-patches, and `DejaVuSans.ttf` at
`/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf`). Generated `.c` files are
committed; normal firmware builds do not need those tools.
