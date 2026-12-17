#pragma once

#include <cstdint>

#include <lvgl.h>

#include "fonts/fonts.h"

namespace tablo {
namespace ui {

/**
 * Design tokens for tablo, per UI_STYLEGUIDE.md.
 *
 * Every UI screen must use these constants instead of raw pixel numbers or
 * hex colours. Layouts are built with LV_USE_FLEX / LV_USE_GRID; absolute
 * positions are not allowed.
 */

/* ------------------------------------------------------------- geometry */
constexpr int32_t UI_SCREEN_W = 480;
constexpr int32_t UI_SCREEN_H = 480;
constexpr int32_t UI_MARGIN = 24;      // outer screen margin
constexpr int32_t UI_GAP = 12;         // gap between cards / blocks
constexpr int32_t UI_CARD_PAD = 20;    // inner padding of every card
constexpr int32_t UI_GAP_INLINE = 4;   // icon + text, arrow + number
constexpr int32_t UI_GAP_BAR = 12;     // progress bar to its value
constexpr int32_t UI_UNIT_GAP = 3;     // number to its unit
constexpr int32_t UI_UNIT_BASELINE_METRIC = 4;  // METRIC 28 + CAPTION 12
constexpr int32_t UI_UNIT_BASELINE_BODY = 2;    // BODY 16 + CAPTION 12
constexpr int32_t UI_UNIT_BASELINE_HERO = 5;    // HERO 48 + BODY 16

constexpr int32_t UI_BORDER_W = 1;
constexpr int32_t UI_DIVIDER_H = 1;
constexpr int32_t UI_METRIC_DIVIDER_H = 56;
constexpr int32_t UI_LETTER_SPACE = 1;

constexpr int32_t UI_RADIUS_CARD = 16;
constexpr int32_t UI_RADIUS_INNER = 8;
constexpr int32_t UI_RADIUS_FULL = LV_RADIUS_CIRCLE;

constexpr int32_t UI_HEADER_H = 32;
constexpr int32_t UI_TOUCH_MIN = 34;
constexpr int32_t UI_DOT = 8;
constexpr int32_t UI_DOT_SMALL = 6;
constexpr int32_t UI_GEAR_HIT = 14;
constexpr int32_t UI_VERSION_HIT_PAD = 10;

/* Canonical component geometry (UI_STYLEGUIDE.md section 6). */
constexpr int32_t UI_ROW_H = 44;          // ui_list_row
constexpr int32_t UI_ROW_SUB_H = 52;      // row with subtitle
constexpr int32_t UI_SUBTITLE_GAP = 2;    // title to subtitle gap
constexpr int32_t UI_ROW_RADIUS = 10;
constexpr int32_t UI_ROW_PAD_H = 14;
constexpr int32_t UI_ROW_VALUE_W = 190;   // right value column in list rows
constexpr int32_t UI_ROW_RIGHT_W = UI_ROW_VALUE_W + 20;  // value + chevron
constexpr int32_t UI_SELECT_ROW_H = 38;   // Wi-Fi / choice list row
constexpr int32_t UI_CAPTION_LINE_H = 16;
constexpr int32_t UI_WEEKDAY_LINE_H = 18;
constexpr int32_t UI_BODY_LINE_H = 22;
constexpr int32_t UI_METRIC_LINE_H = 35;
constexpr int32_t UI_HEADER_STATUS_W = 140;  // stale/status cluster in card header
constexpr int32_t UI_CARD_STATUS_MAX_W =
    UI_HEADER_STATUS_W - UI_DOT_SMALL - UI_GAP_INLINE;
/* Card headers: equal top padding and header-to-divider gap center the row. */
constexpr int32_t UI_CARD_HEADER_PAD = 12;
constexpr int32_t UI_CARD_HEADER_GAP = 12;
constexpr int32_t UI_CARD_DIVIDER_GAP = 12;
constexpr int32_t UI_BTN_H = 40;          // ui_btn_row buttons
constexpr int32_t UI_FIELD_H = 40;        // single-line text input
constexpr int32_t UI_INPUT_PAD_H = 12;
constexpr int32_t UI_INPUT_PAD_V = 8;
constexpr int32_t UI_INNER_PAD = 8;       // nested blocks / modal spacing
constexpr int32_t UI_ICON_SIZE = 48;      // modal status icon
constexpr int32_t UI_SLIDER_H = 10;       // slider track height
constexpr int32_t UI_SLIDER_HIT_PAD = (UI_TOUCH_MIN - UI_SLIDER_H + 1) / 2;
constexpr int32_t UI_ROLLER_PAD_V = 3;    // selected roller row padding
constexpr int32_t UI_BTN_GAP = 10;
constexpr int32_t UI_SWITCH_W = 46;
constexpr int32_t UI_SWITCH_H = 26;
constexpr int32_t UI_SWITCH_HIT_PAD = (UI_TOUCH_MIN - UI_SWITCH_H + 1) / 2;
constexpr int32_t UI_HALF_BTN_PCT = 50;
constexpr int32_t UI_BLOCK_BOTTOM_PAD = 8;
constexpr int32_t UI_TABS_H = 40;
constexpr int32_t UI_TABS_GAP = 2;
constexpr int32_t UI_TABS_PAD = 4;
constexpr int32_t UI_TAB_H = 32;
constexpr int32_t UI_TAB_HIT_PAD = 1;
constexpr int32_t UI_SLIDER_KNOB_PAD = 5;
constexpr int32_t UI_SWITCH_KNOB_PAD = 3;
constexpr int32_t UI_CHART_RADIUS = 8;
constexpr int32_t UI_CHART_LINE_W = 1;

constexpr int32_t UI_PILL_PAD_H = 8;
constexpr int32_t UI_PILL_PAD_V = 3;
constexpr int32_t UI_PILL_RADIUS = 8;

constexpr int32_t UI_BAR_H = 8;

constexpr int32_t UI_CONTENT_X = UI_MARGIN;
constexpr int32_t UI_CONTENT_Y = UI_MARGIN + UI_HEADER_H + UI_GAP;
constexpr int32_t UI_CONTENT_W = UI_SCREEN_W - 2 * UI_MARGIN;
constexpr int32_t UI_CONTENT_H = UI_SCREEN_H - UI_CONTENT_Y - UI_MARGIN;
constexpr int32_t UI_HALF_H = (UI_CONTENT_H - UI_GAP) / 2;

constexpr int32_t UI_PAGE_DOT = 8;
constexpr int32_t UI_PAGE_PILL_W = 24;
constexpr int32_t UI_PAGE_GAP = 8;

/* --------------------------------------------------------------- colours */
constexpr uint32_t UI_COLOR_BG_CANVAS = 0x0A0D10;
/* RGB565-safe card surface (one blue step keeps the canonical cold slate). */
constexpr uint32_t UI_COLOR_BG_CARD = 0x131820;
constexpr uint32_t UI_COLOR_BG_ELEVATED = 0x1C232D;
constexpr uint32_t UI_COLOR_BORDER = 0x202934;

constexpr uint32_t UI_COLOR_TEXT_PRIMARY = 0xF3F6FA;
constexpr uint32_t UI_COLOR_TEXT_SECONDARY = 0x8A99AD;
constexpr uint32_t UI_COLOR_TEXT_TITLE = 0x64748B;
constexpr uint32_t UI_COLOR_TEXT_MUTED = 0x526071;
constexpr uint32_t UI_COLOR_TEXT_CALENDAR = 0xCBD5E1;

constexpr uint32_t UI_COLOR_OK = 0x34D399;
constexpr uint32_t UI_COLOR_OK_TINT = 0x112A22;
constexpr uint32_t UI_COLOR_WARNING = 0xFBBF24;
constexpr uint32_t UI_COLOR_WARNING_TINT = 0x2B2211;
constexpr uint32_t UI_COLOR_ERROR = 0xF87171;
constexpr uint32_t UI_COLOR_ERROR_TINT = 0x2C1518;
constexpr uint32_t UI_COLOR_ACCENT = 0x38BDF8;
constexpr uint32_t UI_COLOR_ACCENT_TINT = 0x10313F;
constexpr uint32_t UI_COLOR_AQI_ORANGE = 0xFB923C;
constexpr uint32_t UI_COLOR_AQI_VIOLET = 0xA78BFA;

/* Evening palette */
constexpr uint32_t UI_COLOR_EVENING_BG = 0x0E0B09;
constexpr uint32_t UI_COLOR_EVENING_PANEL = 0x191410;
constexpr uint32_t UI_COLOR_EVENING_PANEL_ALT = 0x221A14;
constexpr uint32_t UI_COLOR_EVENING_BORDER = 0x30241B;
constexpr uint32_t UI_COLOR_EVENING_TEXT = 0xF1E7DA;
constexpr uint32_t UI_COLOR_EVENING_MUTED = 0xA8937E;
constexpr uint32_t UI_COLOR_EVENING_TITLE = 0x8C7A67;
constexpr uint32_t UI_COLOR_EVENING_CALENDAR = 0xE8DED2;
constexpr uint32_t UI_COLOR_EVENING_MUTED_DIM = 0x6E5F50;
constexpr uint32_t UI_COLOR_EVENING_ACCENT = 0xF0A45C;
constexpr uint32_t UI_COLOR_EVENING_ACCENT_TINT = 0x3A2412;
constexpr uint32_t UI_COLOR_EVENING_AQI_ORANGE = 0xE08A55;
constexpr uint32_t UI_COLOR_EVENING_AQI_VIOLET = 0xB49BD8;
constexpr uint32_t UI_COLOR_EVENING_OK = 0x9BCB6B;
constexpr uint32_t UI_COLOR_EVENING_ERROR = 0xF08A8A;
constexpr uint32_t UI_COLOR_EVENING_WARNING = 0xFFC05A;
constexpr uint32_t UI_COLOR_EVENING_BLUE = 0x90A4AE;
constexpr uint32_t UI_COLOR_EVENING_OK_TINT = 0x1A2312;
constexpr uint32_t UI_COLOR_EVENING_WARNING_TINT = 0x2A2110;
constexpr uint32_t UI_COLOR_EVENING_ERROR_TINT = 0x2A1414;

/* Night palette */
constexpr uint32_t UI_COLOR_NIGHT_BG = 0x05070A;
constexpr uint32_t UI_COLOR_NIGHT_PANEL = 0x0C1015;
constexpr uint32_t UI_COLOR_NIGHT_PANEL_ALT = 0x141A22;
constexpr uint32_t UI_COLOR_NIGHT_BORDER = 0x1A222C;
constexpr uint32_t UI_COLOR_NIGHT_TEXT = 0xDCE6F2;
constexpr uint32_t UI_COLOR_NIGHT_MUTED = 0x7E8DA0;
constexpr uint32_t UI_COLOR_NIGHT_TITLE = 0x5E6C7E;
constexpr uint32_t UI_COLOR_NIGHT_CALENDAR = 0xAEBCCC;
constexpr uint32_t UI_COLOR_NIGHT_MUTED_DIM = 0x4A5666;
constexpr uint32_t UI_COLOR_NIGHT_ACCENT = 0x2E93B8;
constexpr uint32_t UI_COLOR_NIGHT_ACCENT_TINT = 0x0E2A35;
constexpr uint32_t UI_COLOR_NIGHT_AQI_ORANGE = 0xC2783F;
constexpr uint32_t UI_COLOR_NIGHT_AQI_VIOLET = 0x8F7BC4;
constexpr uint32_t UI_COLOR_NIGHT_OK = 0x2FA878;
constexpr uint32_t UI_COLOR_NIGHT_ERROR = 0xC85A5A;
constexpr uint32_t UI_COLOR_NIGHT_WARNING = 0xB98A33;
constexpr uint32_t UI_COLOR_NIGHT_BLUE = 0x4F7DB8;
constexpr uint32_t UI_COLOR_NIGHT_OK_TINT = 0x0E211B;
constexpr uint32_t UI_COLOR_NIGHT_WARNING_TINT = 0x241C0E;
constexpr uint32_t UI_COLOR_NIGHT_ERROR_TINT = 0x241012;

constexpr uint32_t UI_COLOR_OVERLAY = 0x000000;
constexpr uint32_t UI_COLOR_SHADOW = 0x000000;
constexpr lv_opa_t UI_OPA_MODAL = LV_OPA_60;
constexpr int32_t UI_LIGHTEN_ACCENT = 28;
constexpr int32_t UI_LIGHTEN_GHOST = 22;

constexpr lv_opa_t UI_OPA_BORDER = LV_OPA_COVER;

/* ---------------------------------------------------------------- fonts */
inline const lv_font_t* const UI_FONT_HERO = &ui_font_48_bold;
inline const lv_font_t* const UI_FONT_CLOCK = &ui_font_74_bold;
inline const lv_font_t* const UI_FONT_METRIC = &ui_font_28_bold;
inline const lv_font_t* const UI_FONT_BODY = &ui_font_16;
inline const lv_font_t* const UI_FONT_WEEKDAY = &ui_font_14;
inline const lv_font_t* const UI_FONT_CALENDAR = &ui_font_15;
inline const lv_font_t* const UI_FONT_CALENDAR_BOLD = &ui_font_15_bold;
inline const lv_font_t* const UI_FONT_CAPTION = &ui_font_12;
inline const lv_font_t* const UI_FONT_CAPTION_BOLD = &ui_font_12_bold;
inline const lv_font_t* const UI_FONT_ICON_28 = &ui_font_icon_28;
inline const lv_font_t* const UI_FONT_ICON_42 = &ui_font_icon_42;

/* --------------------------------------------------------------- helpers */
inline lv_color_t ui_color(uint32_t hex) { return lv_color_hex(hex); }

/** FNV-1a tint pair used for status badges (text colour + dark background). */
struct UiStatusColors {
  uint32_t text;
  uint32_t tint;
};

constexpr UiStatusColors UI_STATUS_OK{UI_COLOR_OK, UI_COLOR_OK_TINT};
constexpr UiStatusColors UI_STATUS_WARNING{UI_COLOR_WARNING,
                                           UI_COLOR_WARNING_TINT};
constexpr UiStatusColors UI_STATUS_ERROR{UI_COLOR_ERROR, UI_COLOR_ERROR_TINT};

}  // namespace ui
}  // namespace tablo
