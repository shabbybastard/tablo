#pragma once

#include <cstddef>
#include <cstdint>

#include <lvgl.h>

#include "theme.h"

namespace tablo {
namespace ui {

lv_obj_t* make_label(lv_obj_t* parent, const char* text, const lv_style_t* style);
void set_label_text(lv_obj_t* label, const char* text);
void set_label_text_safe(lv_obj_t* label, const char* text);
void set_text_font_if_changed(lv_obj_t* obj, const lv_font_t* font);
void sanitize_text(const char* in, char* out, size_t out_size);

/* Flex-first helpers required by UI_STYLEGUIDE.md. */
/** Base full-screen flex column with screen margins and row gap. */
lv_obj_t* ui_screen();
lv_obj_t* make_flex_card(lv_obj_t* parent);
lv_obj_t* make_flex_row(lv_obj_t* parent, int32_t gap = -1);
lv_obj_t* make_flex_column(lv_obj_t* parent, int32_t gap = -1);
lv_obj_t* make_caption(lv_obj_t* parent, const char* text);
/** Card title: UPPERCASE caption, title colour, letter_space 1. */
lv_obj_t* make_card_title(lv_obj_t* parent, const char* text);
enum class UiValueScale : uint8_t { Body, Metric, Hero };

/** Value and its unit as two labels in a baseline-aligned flex row. */
lv_obj_t* make_value_unit(lv_obj_t* parent, lv_obj_t** value_out,
                          lv_obj_t** unit_out, const char* value_text,
                          const char* unit_text,
                          UiValueScale scale = UiValueScale::Metric);
lv_obj_t* make_status_dot(lv_obj_t* parent, UiColorRole color);
lv_obj_t* make_status_dot_sized(lv_obj_t* parent, UiColorRole color,
                                int32_t size);
lv_obj_t* make_pill(lv_obj_t* parent, const char* text, UiColorRole text_color,
                    UiColorRole bg_color, lv_obj_t** label_out = nullptr);
lv_obj_t* make_progress_bar(lv_obj_t* parent, UiColorRole color);

/* ------------------------------------------------- canonical components */

/** Card: vertical flex, UI_CARD_PAD padding, 12 px row gap. */
lv_obj_t* ui_card(lv_obj_t* parent);
/** Header wrapper with unified top/divider spacing; `card_row_gap` is the
 * card's flex row gap so the divider-to-content gap stays UI_CARD_DIVIDER_GAP. */
lv_obj_t* ui_card_header_block(lv_obj_t* card, int32_t card_row_gap);
/** Right-aligned card status cluster: [label] •, dot pinned to right edge. */
lv_obj_t* ui_card_status_cluster(lv_obj_t* parent);
/** Caption label for ui_card_status_cluster (truncates with dots). */
lv_obj_t* ui_card_status_label(lv_obj_t* status_row, const char* text);
/** Menu row: elevated 44 px row (52 px with subtitle), title/subtitle on the
 * left, value and chevron on the right. Pass a null callback for a
 * non-interactive row. */
lv_obj_t* ui_list_row(lv_obj_t* parent, const char* title,
                      const char* subtitle, lv_event_cb_t callback,
                      void* user_data, lv_obj_t** value_out,
                      lv_obj_t** subtitle_out = nullptr,
                      lv_obj_t** leading_dot_out = nullptr,
                      bool metric_value = false);
/** Canonical settings row: elevated 44 px row (52 px with subtitle), label
 * (with optional subtitle) on the left and a themed switch on the right. */
lv_obj_t* ui_toggle_row(lv_obj_t* parent, const char* label,
                        lv_obj_t** switch_out,
                        lv_event_cb_t callback = nullptr,
                        void* user_data = nullptr,
                        const char* subtitle = nullptr);
/** Metric column: UPPERCASE caption above the value+unit pair. */
lv_obj_t* ui_metric_item(lv_obj_t* parent, const char* caption,
                         const char* unit_text, lv_obj_t** value_out,
                         int32_t grow = 1);
/** One-line action row: 40 px tall, 10 px gap between buttons. */
lv_obj_t* ui_btn_row(lv_obj_t* parent);
/** Primary or secondary 40 px button, optionally flex-growing. */
lv_obj_t* ui_button(lv_obj_t* parent, const char* text, bool primary,
                    lv_event_cb_t callback, void* user_data, bool grow = true,
                    lv_obj_t** label_out = nullptr);
lv_obj_t* ui_divider(lv_obj_t* parent);
lv_obj_t* ui_metric_divider(lv_obj_t* parent);
lv_obj_t* ui_spacer(lv_obj_t* parent, int32_t min_height = 0);
/** Space-between flex row used as a card header shell. */
lv_obj_t* ui_card_header_row(lv_obj_t* parent);
/** Dots-truncated single-line text (BODY or CAPTION height). */
lv_obj_t* ui_text_line(lv_obj_t* parent, const char* text,
                       const lv_font_t* font, UiColorRole color, bool in_row);
/** Themed toggle used by settings rows. */
lv_obj_t* ui_switch(lv_obj_t* parent);
/** Card header: UPPERCASE caption on the left, dot + status on the right. */
lv_obj_t* ui_card_header(lv_obj_t* parent, const char* title,
                         const char* status_text, lv_obj_t** dot_out,
                         lv_obj_t** status_out);

/* ---------------------------------------------------------- modals/controls */

struct UiModal {
  lv_obj_t* overlay = nullptr;
  lv_obj_t* panel = nullptr;
};

/** Full-screen dimmed top-layer overlay with a centered 100%-wide panel. */
UiModal ui_modal_open(bool hidden = false, bool full_height = false);

/** Standard modal title (METRIC, dots) and caption hint line. */
lv_obj_t* ui_modal_title(lv_obj_t* panel, const char* text);
lv_obj_t* ui_modal_hint(lv_obj_t* panel, const char* text);

/** Themed roller shared by intervals, timezone, date format and time picker. */
lv_obj_t* ui_roller(lv_obj_t* parent, const char* options, uint16_t selected,
                    uint16_t visible_rows = 3);

struct UiTextModalOptions {
  const char* title = "";
  const char* subtitle = nullptr;
  const char* hint = nullptr;
  const char* placeholder = "";
  const char* initial_text = "";
  uint32_t max_length = 64;
  const char* accepted_chars = nullptr;
  bool password = false;
  bool hidden = false;
};

struct UiTextModalWidgets {
  lv_obj_t* overlay = nullptr;
  lv_obj_t* panel = nullptr;
  lv_obj_t* title = nullptr;
  lv_obj_t* subtitle = nullptr;
  lv_obj_t* hint = nullptr;
  lv_obj_t* textarea = nullptr;
  lv_obj_t* keyboard = nullptr;
  lv_obj_t* actions = nullptr;
};

/** Text-input modal: optional subtitle/hint, themed textarea, keyboard with
 * Montserrat glyphs and an empty standard button row for the caller. */
UiTextModalWidgets ui_text_modal(const UiTextModalOptions& options);

void remove_flags(lv_obj_t* obj, uint32_t flags);

/** "2 д 4 ч", "3 ч 12 мин", "42 мин". */
void format_uptime(uint32_t seconds, char* out, size_t out_size);
/** Freshness text only when data is older than 3 minutes. */
bool format_freshness(uint32_t uptime_s, uint32_t updated_uptime_s, char* out,
                      size_t out_size);

UiColorRole aqi_role(int aqi);
const char* aqi_text(int aqi);
/** PM2.5 colour role aligned with miio_quality_text() thresholds. */
UiColorRole pm25_role(int pm25);

}  // namespace ui
}  // namespace tablo
