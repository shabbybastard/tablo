#pragma once

/*
 * UI fonts for tablo.
 *
 * Primary typeface: Inter (SIL Open Font License 1.1), with tabular figures
 * frozen via pyftfeatfreeze -f tnum. See OFL.txt in this directory.
 *
 *   ui_font_12 / ui_font_12_bold  caption 12 px (Medium / SemiBold)
 *   ui_font_14                   weekday 14 px (Medium)
 *   ui_font_15 / ui_font_15_bold calendar 15 px (Medium / SemiBold, digits)
 *   ui_font_16                   body 16 px (Medium)
 *   ui_font_28_bold              metric 28 px (SemiBold)
 *   ui_font_48_bold              hero 48 px (Bold, digits/.-: only)
 *   ui_font_74_bold              clock 74 px (Bold, digits/colon only)
 *
 * Icon fallback glyphs missing from Inter come from DejaVu Sans
 * (see DejaVu-LICENSE.txt for the Bitstream Vera licence):
 *   ui_font_icon_28              gear U+2699
 *   ui_font_icon_42              weather glyphs U+2600/2601/2602/2614/2744/26A1
 *
 * Regenerate with scripts/gen_fonts.sh.
 */

#include <lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

LV_FONT_DECLARE(ui_font_12)
LV_FONT_DECLARE(ui_font_12_bold)
LV_FONT_DECLARE(ui_font_14)
LV_FONT_DECLARE(ui_font_15)
LV_FONT_DECLARE(ui_font_15_bold)
LV_FONT_DECLARE(ui_font_16)
LV_FONT_DECLARE(ui_font_28_bold)
LV_FONT_DECLARE(ui_font_48_bold)
LV_FONT_DECLARE(ui_font_74_bold)
LV_FONT_DECLARE(ui_font_icon_28)
LV_FONT_DECLARE(ui_font_icon_42)

#ifdef __cplusplus
}
#endif
