#include "widgets.h"

#include <cstdio>
#include <cstring>

#include "ui_theme.h"

namespace tablo {
namespace ui {

lv_obj_t* make_label(lv_obj_t* parent, const char* text, const lv_style_t* style) {
  lv_obj_t* label = lv_label_create(parent);
  lv_label_set_text(label, text != nullptr ? text : "");
  lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_add_flag(label, LV_OBJ_FLAG_EVENT_BUBBLE);
  if (style != nullptr) {
    lv_obj_add_style(label, style, 0);
  }
  remove_flags(label, LV_OBJ_FLAG_SCROLLABLE);
  return label;
}


/* ------------------------------------------------------------ flex helpers */

lv_obj_t* ui_screen() {
  lv_obj_t* scr = lv_obj_create(nullptr);
  lv_obj_remove_style_all(scr);
  lv_obj_add_style(scr, &theme().screen, 0);
  remove_flags(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_scrollbar_mode(scr, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_layout(scr, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(scr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_all(scr, UI_MARGIN, 0);
  lv_obj_set_style_pad_row(scr, UI_GAP, 0);
  return scr;
}

lv_obj_t* make_flex_card(lv_obj_t* parent) {
  lv_obj_t* card = lv_obj_create(parent);
  lv_obj_remove_style_all(card);
  lv_obj_add_flag(card, LV_OBJ_FLAG_EVENT_BUBBLE);
  lv_obj_add_style(card, &theme().card, 0);
  remove_flags(card, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_layout(card, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_all(card, UI_CARD_PAD, 0);
  lv_obj_set_style_pad_row(card, UI_GAP_INLINE, 0);
  return card;
}

lv_obj_t* make_flex_row(lv_obj_t* parent, int32_t gap) {
  lv_obj_t* row = lv_obj_create(parent);
  lv_obj_remove_style_all(row);
  lv_obj_add_flag(row, LV_OBJ_FLAG_EVENT_BUBBLE);
  remove_flags(row, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_layout(row, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_all(row, 0, 0);
  lv_obj_set_style_pad_column(row, gap < 0 ? UI_GAP_INLINE : gap, 0);
  lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
  return row;
}

lv_obj_t* make_flex_column(lv_obj_t* parent, int32_t gap) {
  lv_obj_t* column = lv_obj_create(parent);
  lv_obj_remove_style_all(column);
  lv_obj_add_flag(column, LV_OBJ_FLAG_EVENT_BUBBLE);
  remove_flags(column, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_layout(column, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(column, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_all(column, 0, 0);
  lv_obj_set_style_pad_row(column, gap < 0 ? UI_GAP_INLINE : gap, 0);
  lv_obj_set_width(column, LV_PCT(100));
  lv_obj_set_height(column, LV_SIZE_CONTENT);
  return column;
}

lv_obj_t* make_caption(lv_obj_t* parent, const char* text) {
  lv_obj_t* label = make_label(parent, text, nullptr);
  lv_obj_set_style_text_font(label, UI_FONT_CAPTION, 0);
  set_text_role(label, UiColorRole::MutedDim);
  lv_obj_set_style_text_letter_space(label, UI_LETTER_SPACE, 0);
  lv_obj_set_size(label, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  return label;
}

lv_obj_t* make_card_title(lv_obj_t* parent, const char* text) {
  lv_obj_t* label = make_label(parent, text, nullptr);
  lv_obj_set_style_text_font(label, UI_FONT_CAPTION, 0);
  set_text_role(label, UiColorRole::Title);
  lv_obj_set_style_text_letter_space(label, UI_LETTER_SPACE, 0);
  lv_obj_set_size(label, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  return label;
}

lv_obj_t* make_value_unit(lv_obj_t* parent, lv_obj_t** value_out,
                          lv_obj_t** unit_out, const char* value_text,
                          const char* unit_text, UiValueScale scale) {
  const lv_font_t* value_font = UI_FONT_METRIC;
  const lv_font_t* unit_font = UI_FONT_CAPTION;
  int32_t baseline = UI_UNIT_BASELINE_METRIC;
  if (scale == UiValueScale::Hero) {
    value_font = UI_FONT_HERO;
    unit_font = UI_FONT_BODY;
    baseline = UI_UNIT_BASELINE_HERO;
  } else if (scale == UiValueScale::Body) {
    value_font = UI_FONT_BODY;
    unit_font = UI_FONT_CAPTION;
    baseline = UI_UNIT_BASELINE_BODY;
  }
  const bool percent_unit =
      unit_text != nullptr && std::strcmp(unit_text, "%") == 0;
  const int32_t unit_gap = percent_unit ? 0 : UI_UNIT_GAP;
  lv_obj_t* row = make_flex_row(parent, unit_gap);
  lv_obj_set_style_pad_column(row, unit_gap, 0);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END,
                        LV_FLEX_ALIGN_START);
  lv_obj_set_width(row, LV_SIZE_CONTENT);
  lv_obj_t* value = make_label(row, value_text, nullptr);
  lv_obj_set_style_text_font(value, value_font, 0);
  set_text_role(value, UiColorRole::Text);
  lv_obj_set_size(value, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  if (value_out != nullptr) *value_out = value;
  lv_obj_t* unit = make_label(row, unit_text, nullptr);
  lv_obj_set_style_text_font(unit, unit_font, 0);
  set_text_role(unit, UiColorRole::Muted);
  /* Bottom padding lifts the smaller unit glyph to the digits' baseline. */
  lv_obj_set_style_pad_bottom(unit, baseline, 0);
  lv_obj_set_size(unit, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  if (unit_out != nullptr) *unit_out = unit;
  return row;
}

lv_obj_t* make_status_dot_sized(lv_obj_t* parent, UiColorRole color,
                                int32_t size) {
  lv_obj_t* dot = lv_obj_create(parent);
  lv_obj_remove_style_all(dot);
  lv_obj_add_flag(dot, LV_OBJ_FLAG_EVENT_BUBBLE);
  lv_obj_set_size(dot, size, size);
  lv_obj_set_style_radius(dot, UI_RADIUS_FULL, 0);
  lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
  set_bg_role(dot, color);
  remove_flags(dot, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  return dot;
}

lv_obj_t* make_status_dot(lv_obj_t* parent, UiColorRole color) {
  return make_status_dot_sized(parent, color, UI_DOT);
}

lv_obj_t* make_pill(lv_obj_t* parent, const char* text, UiColorRole text_color,
                    UiColorRole bg_color, lv_obj_t** label_out) {
  lv_obj_t* pill = lv_obj_create(parent);
  lv_obj_remove_style_all(pill);
  lv_obj_add_flag(pill, LV_OBJ_FLAG_EVENT_BUBBLE);
  lv_obj_add_style(pill, &theme().pill, 0);
  lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
  set_bg_role(pill, bg_color);
  lv_obj_set_size(pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_layout(pill, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(pill, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(pill, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  remove_flags(pill, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t* label = make_label(pill, text, nullptr);
  lv_obj_set_style_text_font(label, UI_FONT_CAPTION_BOLD, 0);
  set_text_role(label, text_color);
  lv_obj_set_size(label, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  if (label_out != nullptr) *label_out = label;
  return pill;
}

lv_obj_t* make_progress_bar(lv_obj_t* parent, UiColorRole color) {
  lv_obj_t* bar = lv_bar_create(parent);
  lv_obj_remove_style_all(bar);
  lv_obj_set_height(bar, UI_BAR_H);
  lv_obj_set_style_radius(bar, UI_RADIUS_FULL, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_MAIN);
  set_bg_role(bar, UiColorRole::PanelAlt, LV_PART_MAIN);
  lv_obj_set_style_radius(bar, UI_RADIUS_FULL, LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_INDICATOR);
  set_bg_role(bar, color, LV_PART_INDICATOR);
  remove_flags(bar, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_bar_set_range(bar, 0, 100);
  lv_bar_set_value(bar, 0, LV_ANIM_OFF);
  return bar;
}

/* ------------------------------------------------- canonical components */

lv_obj_t* ui_card(lv_obj_t* parent) {
  lv_obj_t* card = make_flex_card(parent);
  lv_obj_set_style_pad_row(card, UI_GAP, 0);
  return card;
}

lv_obj_t* ui_card_header_block(lv_obj_t* card, int32_t card_row_gap) {
  lv_obj_set_style_pad_top(card, UI_CARD_HEADER_PAD, 0);
  lv_obj_t* block = make_flex_column(card, UI_CARD_HEADER_GAP);
  lv_obj_set_width(block, LV_PCT(100));
  const int32_t extra = UI_CARD_DIVIDER_GAP - card_row_gap;
  if (extra > 0) {
    lv_obj_set_style_pad_bottom(block, extra, 0);
  }
  return block;
}

lv_obj_t* ui_card_status_cluster(lv_obj_t* parent) {
  lv_obj_t* row = make_flex_row(parent, UI_GAP_INLINE);
  lv_obj_set_width(row, UI_HEADER_STATUS_W);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_START);
  return row;
}

lv_obj_t* ui_card_status_label(lv_obj_t* status_row, const char* text) {
  lv_obj_t* label = make_label(status_row, text, nullptr);
  lv_obj_set_style_text_font(label, UI_FONT_CAPTION, 0);
  set_text_role(label, UiColorRole::Muted);
  lv_obj_set_size(label, LV_SIZE_CONTENT, UI_CAPTION_LINE_H);
  lv_obj_set_style_max_width(label, UI_CARD_STATUS_MAX_W, 0);
  lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_RIGHT, 0);
  lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
  return label;
}

lv_obj_t* ui_list_row(lv_obj_t* parent, const char* title,
                      const char* subtitle, lv_event_cb_t callback,
                      void* user_data, lv_obj_t** value_out,
                      lv_obj_t** subtitle_out, lv_obj_t** leading_dot_out,
                      bool metric_value) {
  lv_obj_t* row = lv_obj_create(parent);
  lv_obj_remove_style_all(row);
  lv_obj_add_style(row, &theme().button_ghost, 0);
  if (callback != nullptr) {
    lv_obj_add_style(row, &theme().button_ghost_pressed, LV_STATE_PRESSED);
    lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(row, callback, LV_EVENT_CLICKED, user_data);
  }
  remove_flags(row, LV_OBJ_FLAG_SCROLLABLE);
  const bool has_subtitle =
      subtitle_out != nullptr ||
      (subtitle != nullptr && subtitle[0] != '\0');
  lv_obj_set_size(row, LV_PCT(100),
                  has_subtitle ? UI_ROW_SUB_H : UI_ROW_H);
  lv_obj_set_style_radius(row, UI_ROW_RADIUS, 0);
  lv_obj_set_style_border_width(row, 0, 0);
  lv_obj_set_style_pad_hor(row, UI_ROW_PAD_H, 0);
  lv_obj_set_style_pad_ver(row, 0, 0);
  lv_obj_set_layout(row, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(row, UI_GAP_INLINE, 0);
  /* Keep the row stable while pressed (the shared pressed style resets the
   * box padding/border otherwise). */
  lv_obj_set_style_pad_hor(row, UI_ROW_PAD_H, LV_STATE_PRESSED);
  lv_obj_set_style_pad_ver(row, 0, LV_STATE_PRESSED);
  lv_obj_set_style_border_width(row, 0, LV_STATE_PRESSED);

  if (leading_dot_out != nullptr) {
    *leading_dot_out = make_status_dot(row, UiColorRole::Muted);
  }

  lv_obj_t* left = make_flex_column(row, has_subtitle ? UI_SUBTITLE_GAP : 0);
  lv_obj_set_width(left, 0);
  lv_obj_set_flex_grow(left, 1);

  lv_obj_t* title_label = make_label(left, title, nullptr);
  lv_obj_set_style_text_font(title_label, UI_FONT_BODY, 0);
  set_text_role(title_label, UiColorRole::Text);
  lv_obj_set_width(title_label, LV_PCT(100));
  lv_label_set_long_mode(title_label, LV_LABEL_LONG_MODE_DOTS);

  if (subtitle_out != nullptr) {
    lv_obj_t* sub = make_label(left, subtitle != nullptr ? subtitle : "",
                               nullptr);
    lv_obj_set_style_text_font(sub, UI_FONT_CAPTION, 0);
    set_text_role(sub, UiColorRole::Muted);
    lv_obj_set_size(sub, LV_PCT(100), UI_CAPTION_LINE_H);
    lv_label_set_long_mode(sub, LV_LABEL_LONG_MODE_DOTS);
    *subtitle_out = sub;
  } else if (subtitle != nullptr && subtitle[0] != '\0') {
    lv_obj_t* sub = make_label(left, subtitle, nullptr);
    lv_obj_set_style_text_font(sub, UI_FONT_CAPTION, 0);
    set_text_role(sub, UiColorRole::Muted);
    lv_obj_set_size(sub, LV_PCT(100), UI_CAPTION_LINE_H);
    lv_label_set_long_mode(sub, LV_LABEL_LONG_MODE_DOTS);
  }

  lv_obj_t* right = make_flex_row(row, UI_GAP_INLINE);
  int32_t right_width = LV_SIZE_CONTENT;
  if (!metric_value && value_out != nullptr) {
    right_width = callback != nullptr ? UI_ROW_RIGHT_W : UI_ROW_VALUE_W;
  }
  lv_obj_set_width(right, right_width);
  lv_obj_set_flex_align(right,
                        metric_value ? LV_FLEX_ALIGN_START
                                     : LV_FLEX_ALIGN_END,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  if (value_out != nullptr) {
    lv_obj_t* value = make_label(right, "", nullptr);
    if (metric_value) {
      lv_obj_set_style_text_font(value, UI_FONT_METRIC, 0);
      set_text_role(value, UiColorRole::Accent);
      lv_obj_set_size(value, UI_ROW_VALUE_W, UI_METRIC_LINE_H);
    } else {
      lv_obj_set_style_text_font(value, UI_FONT_CAPTION, 0);
      set_text_role(value, UiColorRole::Muted);
      lv_obj_set_size(value, UI_ROW_VALUE_W, UI_CAPTION_LINE_H);
    }
    lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(value, LV_LABEL_LONG_MODE_DOTS);
    *value_out = value;
  }

  if (callback != nullptr) {
    lv_obj_t* arrow = make_label(right, ">", nullptr);
    lv_obj_set_style_text_font(arrow,
                               metric_value ? UI_FONT_BODY : UI_FONT_CAPTION,
                               0);
    set_text_role(arrow, UiColorRole::Accent);
    lv_obj_set_size(arrow, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  }
  return row;
}

lv_obj_t* ui_toggle_row(lv_obj_t* parent, const char* label,
                        lv_obj_t** switch_out, lv_event_cb_t callback,
                        void* user_data, const char* subtitle) {
  lv_obj_t* row = lv_obj_create(parent);
  lv_obj_remove_style_all(row);
  lv_obj_add_style(row, &theme().button_ghost, 0);
  lv_obj_set_style_radius(row, UI_ROW_RADIUS, 0);
  lv_obj_set_style_border_width(row, 0, 0);
  lv_obj_set_style_pad_hor(row, UI_ROW_PAD_H, 0);
  lv_obj_set_style_pad_ver(row, 0, 0);
  const bool has_subtitle = subtitle != nullptr && subtitle[0] != '\0';
  lv_obj_set_size(row, LV_PCT(100),
                  has_subtitle ? UI_ROW_SUB_H : UI_ROW_H);
  remove_flags(row, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_layout(row, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(row, UI_GAP_INLINE, 0);

  lv_obj_t* left = make_flex_column(row, has_subtitle ? UI_SUBTITLE_GAP : 0);
  lv_obj_set_width(left, 0);
  lv_obj_set_flex_grow(left, 1);

  lv_obj_t* caption = make_label(left, label, nullptr);
  lv_obj_set_style_text_font(caption, UI_FONT_BODY, 0);
  set_text_role(caption, UiColorRole::Text);
  lv_obj_set_width(caption, LV_PCT(100));
  lv_label_set_long_mode(caption, LV_LABEL_LONG_MODE_DOTS);

  if (subtitle != nullptr && subtitle[0] != '\0') {
    lv_obj_t* sub = make_label(left, subtitle, nullptr);
    lv_obj_set_style_text_font(sub, UI_FONT_CAPTION, 0);
    set_text_role(sub, UiColorRole::Muted);
    lv_obj_set_size(sub, LV_PCT(100), UI_CAPTION_LINE_H);
    lv_label_set_long_mode(sub, LV_LABEL_LONG_MODE_DOTS);
  }

  lv_obj_t* sw = ui_switch(row);
  if (switch_out != nullptr) *switch_out = sw;
  if (callback != nullptr) {
    lv_obj_add_event_cb(sw, callback, LV_EVENT_VALUE_CHANGED, user_data);
  }
  return row;
}

lv_obj_t* ui_metric_item(lv_obj_t* parent, const char* caption,
                         const char* unit_text, lv_obj_t** value_out,
                         int32_t grow) {
  lv_obj_t* column = make_flex_column(parent, UI_GAP_INLINE);
  if (grow > 0) {
    lv_obj_set_width(column, 0);
    lv_obj_set_flex_grow(column, grow);
  } else {
    lv_obj_set_width(column, LV_SIZE_CONTENT);
  }

  lv_obj_t* caption_label = make_caption(column, caption);
  if (grow > 0) {
    lv_obj_set_width(caption_label, LV_PCT(100));
    lv_label_set_long_mode(caption_label, LV_LABEL_LONG_MODE_DOTS);
  } else {
    lv_obj_set_width(caption_label, LV_SIZE_CONTENT);
  }

  make_value_unit(column, value_out, nullptr, "--", unit_text,
                  UiValueScale::Metric);
  return column;
}

lv_obj_t* ui_btn_row(lv_obj_t* parent) {
  lv_obj_t* row = make_flex_row(parent, UI_BTN_GAP);
  lv_obj_set_width(row, LV_PCT(100));
  lv_obj_set_height(row, UI_BTN_H);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  return row;
}

lv_obj_t* ui_button(lv_obj_t* parent, const char* text, bool primary,
                    lv_event_cb_t callback, void* user_data, bool grow,
                    lv_obj_t** label_out) {
  lv_obj_t* button = lv_button_create(parent);
  lv_obj_remove_style_all(button);
  lv_obj_add_style(button, primary ? &theme().button_primary
                                   : &theme().button_ghost,
                   0);
  lv_obj_add_style(button, primary ? &theme().button_primary_pressed
                                   : &theme().button_ghost_pressed,
                   LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(button, 0, 0);
  lv_obj_set_style_radius(button, UI_RADIUS_INNER, 0);
  remove_flags(button, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_height(button, UI_BTN_H);
  if (grow) {
    lv_obj_set_width(button, 0);
    lv_obj_set_flex_grow(button, 1);
  } else {
    lv_obj_set_width(button, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(button, UI_GAP, 0);
  }
  if (callback != nullptr) {
    lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, user_data);
  }

  lv_obj_t* label = make_label(button, text, nullptr);
  lv_obj_set_style_text_font(label, UI_FONT_BODY, 0);
  set_text_role(label, primary ? UiColorRole::DarkText : UiColorRole::Text);
  lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_width(label, LV_PCT(100));
  lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_center(label);
  if (label_out != nullptr) *label_out = label;
  return button;
}

lv_obj_t* ui_divider(lv_obj_t* parent) {
  lv_obj_t* line = lv_obj_create(parent);
  lv_obj_remove_style_all(line);
  lv_obj_set_size(line, LV_PCT(100), UI_DIVIDER_H);
  lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
  set_bg_role(line, UiColorRole::Border);
  remove_flags(line, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  return line;
}

lv_obj_t* ui_metric_divider(lv_obj_t* parent) {
  lv_obj_t* line = lv_obj_create(parent);
  lv_obj_remove_style_all(line);
  lv_obj_set_size(line, UI_DIVIDER_H, UI_METRIC_DIVIDER_H);
  lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
  set_bg_role(line, UiColorRole::Border);
  remove_flags(line, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  return line;
}

lv_obj_t* ui_spacer(lv_obj_t* parent, int32_t min_height) {
  lv_obj_t* spacer = lv_obj_create(parent);
  lv_obj_remove_style_all(spacer);
  remove_flags(spacer, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_size(spacer, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  if (min_height > 0) lv_obj_set_style_min_height(spacer, min_height, 0);
  lv_obj_set_flex_grow(spacer, 1);
  return spacer;
}

lv_obj_t* ui_card_header_row(lv_obj_t* parent) {
  lv_obj_t* row = make_flex_row(parent, UI_GAP_INLINE);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  lv_obj_set_width(row, LV_PCT(100));
  return row;
}

lv_obj_t* ui_text_line(lv_obj_t* parent, const char* text,
                       const lv_font_t* font, UiColorRole color, bool in_row) {
  lv_obj_t* label = make_label(parent, text, nullptr);
  lv_obj_set_style_text_font(label, font, 0);
  set_text_role(label, color);
  lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_height(label, font == UI_FONT_CAPTION ? UI_CAPTION_LINE_H
                                                   : UI_BODY_LINE_H);
  if (in_row) {
    lv_obj_set_width(label, 0);
    lv_obj_set_flex_grow(label, 1);
  } else {
    lv_obj_set_width(label, LV_PCT(100));
  }
  return label;
}

lv_obj_t* ui_switch(lv_obj_t* parent) {
  lv_obj_t* sw = lv_switch_create(parent);
  lv_obj_set_size(sw, UI_SWITCH_W, UI_SWITCH_H);
  lv_obj_add_style(sw, &theme().switch_track, LV_PART_MAIN);
  lv_obj_add_style(sw, &theme().switch_indicator_off, LV_PART_INDICATOR);
  lv_obj_add_style(
      sw, &theme().switch_indicator_on,
      static_cast<lv_style_selector_t>(static_cast<uint32_t>(LV_PART_INDICATOR) |
                                       static_cast<uint32_t>(LV_STATE_CHECKED)));
  lv_obj_add_style(sw, &theme().switch_knob, LV_PART_KNOB);
  lv_obj_set_style_margin_right(sw, UI_GAP_INLINE, 0);
  lv_obj_set_ext_click_area(sw, UI_SWITCH_HIT_PAD);
  return sw;
}

lv_obj_t* ui_card_header(lv_obj_t* parent, const char* title,
                         const char* status_text, lv_obj_t** dot_out,
                         lv_obj_t** status_out) {
  lv_obj_t* header = make_flex_row(parent, UI_GAP);
  lv_obj_set_flex_align(header, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_width(header, LV_PCT(100));
  make_caption(header, title);

  lv_obj_t* right = make_flex_row(header, UI_GAP_INLINE);
  lv_obj_set_width(right, UI_HEADER_STATUS_W);
  lv_obj_set_flex_align(right, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  if (dot_out != nullptr) {
    *dot_out = make_status_dot(right, UiColorRole::Muted);
  }
  lv_obj_t* status = make_label(right, status_text, nullptr);
  lv_obj_set_style_text_font(status, UI_FONT_CAPTION, 0);
  set_text_role(status, UiColorRole::Muted);
  lv_label_set_long_mode(status, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_width(status, LV_SIZE_CONTENT);
  lv_obj_set_height(status, UI_CAPTION_LINE_H);
  lv_obj_set_style_max_width(status, UI_CARD_STATUS_MAX_W, 0);
  if (status_out != nullptr) *status_out = status;
  return header;
}

/* ------------------------------------------------------ modals / controls */

UiModal ui_modal_open(bool hidden, bool full_height) {
  UiModal modal;
  modal.overlay = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(modal.overlay);
  lv_obj_set_size(modal.overlay, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_bg_color(modal.overlay, ui_color(UI_COLOR_OVERLAY), 0);
  lv_obj_set_style_bg_opa(modal.overlay, UI_OPA_MODAL, 0);
  lv_obj_set_style_pad_all(modal.overlay, UI_MARGIN, 0);
  lv_obj_set_layout(modal.overlay, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(modal.overlay, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(modal.overlay, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  remove_flags(modal.overlay, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(modal.overlay, LV_OBJ_FLAG_CLICKABLE);
  if (hidden) lv_obj_add_flag(modal.overlay, LV_OBJ_FLAG_HIDDEN);

  modal.panel = make_flex_card(modal.overlay);
  lv_obj_set_width(modal.panel, LV_PCT(100));
  lv_obj_set_height(modal.panel,
                    full_height ? LV_PCT(100) : LV_SIZE_CONTENT);
  lv_obj_set_style_pad_row(modal.panel, UI_GAP, 0);
  return modal;
}

lv_obj_t* ui_modal_title(lv_obj_t* panel, const char* text) {
  lv_obj_t* title = make_label(panel, text, nullptr);
  lv_obj_set_style_text_font(title, UI_FONT_METRIC, 0);
  set_text_role(title, UiColorRole::Text);
  lv_obj_set_size(title, LV_PCT(100), UI_METRIC_LINE_H);
  lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
  return title;
}

lv_obj_t* ui_modal_hint(lv_obj_t* panel, const char* text) {
  lv_obj_t* hint = make_label(panel, text, nullptr);
  lv_obj_set_style_text_font(hint, UI_FONT_CAPTION, 0);
  set_text_role(hint, UiColorRole::Muted);
  lv_obj_set_size(hint, LV_PCT(100), UI_CAPTION_LINE_H);
  lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_DOTS);
  return hint;
}

lv_obj_t* ui_roller(lv_obj_t* parent, const char* options, uint16_t selected,
                    uint16_t visible_rows) {
  lv_obj_t* roller = lv_roller_create(parent);
  lv_obj_set_width(roller, LV_PCT(100));
  lv_obj_add_style(roller, &theme().roller_main, LV_PART_MAIN);
  lv_obj_add_style(roller, &theme().roller_selected, LV_PART_SELECTED);
  lv_roller_set_options(roller, options, LV_ROLLER_MODE_NORMAL);
  lv_roller_set_visible_row_count(roller, visible_rows);
  lv_roller_set_selected(roller, selected, LV_ANIM_OFF);
  return roller;
}

UiTextModalWidgets ui_text_modal(const UiTextModalOptions& options) {
  UiTextModalWidgets modal;
  UiModal base = ui_modal_open(options.hidden, true);
  modal.overlay = base.overlay;
  modal.panel = base.panel;
  modal.title = ui_modal_title(modal.panel, options.title);

  if (options.subtitle != nullptr) {
    lv_obj_t* subtitle = make_label(modal.panel, options.subtitle, nullptr);
    lv_obj_set_style_text_font(subtitle, UI_FONT_CAPTION, 0);
    set_text_role(subtitle, UiColorRole::Muted);
    lv_obj_set_size(subtitle, LV_PCT(100), UI_CAPTION_LINE_H);
    lv_label_set_long_mode(subtitle, LV_LABEL_LONG_MODE_DOTS);
    modal.subtitle = subtitle;
  }

  if (options.hint != nullptr) {
    modal.hint = ui_modal_hint(modal.panel, options.hint);
  }

  modal.textarea = lv_textarea_create(modal.panel);
  lv_obj_set_size(modal.textarea, LV_PCT(100), UI_FIELD_H);
  lv_obj_add_style(modal.textarea, &theme().input, 0);
  lv_textarea_set_one_line(modal.textarea, true);
  lv_textarea_set_max_length(modal.textarea, options.max_length);
  if (options.accepted_chars != nullptr) {
    lv_textarea_set_accepted_chars(modal.textarea, options.accepted_chars);
  }
  if (options.placeholder != nullptr) {
    lv_textarea_set_placeholder_text(modal.textarea, options.placeholder);
  }
  if (options.password) {
    lv_textarea_set_password_mode(modal.textarea, true);
  }
  if (options.initial_text != nullptr && options.initial_text[0] != '\0') {
    lv_textarea_set_text(modal.textarea, options.initial_text);
  }

  modal.keyboard = lv_keyboard_create(modal.panel);
  /* lv_keyboard bottom-aligns itself; reset that so flex owns the position. */
  lv_obj_set_align(modal.keyboard, LV_ALIGN_DEFAULT);
  lv_obj_set_width(modal.keyboard, LV_PCT(100));
  lv_obj_set_height(modal.keyboard, 0);
  lv_obj_set_flex_grow(modal.keyboard, 1);
  /* Montserrat carries the FontAwesome PUA glyphs for backspace/enter. */
  lv_obj_set_style_text_font(modal.keyboard, &lv_font_montserrat_14, 0);
  lv_keyboard_set_textarea(modal.keyboard, modal.textarea);

  modal.actions = ui_btn_row(modal.panel);
  return modal;
}

void set_label_text(lv_obj_t* label, const char* text) {
  if (label == nullptr) {
    return;
  }
  const char* next = text != nullptr ? text : "";
  const char* current = lv_label_get_text(label);
  if (current == nullptr || std::strcmp(current, next) != 0) {
    lv_label_set_text(label, next);
  }
}

void sanitize_text(const char* in, char* out, size_t out_size) {
  if (out == nullptr || out_size == 0) {
    return;
  }
  if (in == nullptr) {
    in = "";
  }
  const auto* p = reinterpret_cast<const unsigned char*>(in);
  size_t used = 0;
  const auto put = [&](char c) {
    if (used + 1 < out_size) {
      out[used++] = c;
    }
  };

  while (*p != 0 && used + 1 < out_size) {
    /* Never let control bytes (including CR/LF from a Wi-Fi SSID or an API
     * status) reach an LVGL label or a roller option list. */
    if (*p < 0x20 || *p == 0x7F) {
      put(' ');
      ++p;
      continue;
    }
    /* The generated glyph set intentionally stays small: normalise a few
     * common typographic characters that APIs may return into ASCII. */
    if (p[0] == 0xE2 && p[1] == 0x80) {
      if (p[2] == 0xA6) {  /* … */
        put('.');
        put('.');
        put('.');
        p += 3;
        continue;
      }
      if (p[2] == 0x93 || p[2] == 0x94) {  /* – — */
        put('-');
        p += 3;
        continue;
      }
      if (p[2] == 0x98 || p[2] == 0x99) {  /* ‘ ’ */
        put('\'');
        p += 3;
        continue;
      }
      if (p[2] == 0x9C || p[2] == 0x9D) {  /* “ ” */
        put('"');
        p += 3;
        continue;
      }
    }
    if (p[0] == 0xC2 && p[1] == 0xA0) {  /* non-breaking space */
      put(' ');
      p += 2;
      continue;
    }
    if (p[0] == 0xC2 && (p[1] == 0xAB || p[1] == 0xBB)) {  /* « » */
      put('"');
      p += 2;
      continue;
    }
    put(static_cast<char>(*p));
    ++p;
  }
  out[used] = '\0';
}

void set_label_text_safe(lv_obj_t* label, const char* text) {
  char buffer[192];
  sanitize_text(text, buffer, sizeof(buffer));
  set_label_text(label, buffer);
}

void set_text_font_if_changed(lv_obj_t* obj, const lv_font_t* font) {
  if (obj == nullptr || font == nullptr) return;
  if (lv_obj_get_style_text_font(obj, 0) != font) {
    lv_obj_set_style_text_font(obj, font, 0);
  }
}

void remove_flags(lv_obj_t* obj, uint32_t flags) {
  if (obj == nullptr) {
    return;
  }
  lv_obj_remove_flag(obj, static_cast<lv_obj_flag_t>(flags));
}

bool format_freshness(uint32_t uptime_s, uint32_t updated_uptime_s, char* out,
                      size_t out_size) {
  out[0] = '\0';
  if (updated_uptime_s == 0 || uptime_s < updated_uptime_s) return false;
  const uint32_t age = uptime_s - updated_uptime_s;
  if (age < 180U) return false;
  if (age < 3600U) {
    std::snprintf(out, out_size, "%u мин назад",
                  static_cast<unsigned>(age / 60U));
  } else {
    std::snprintf(out, out_size, "%u ч назад",
                  static_cast<unsigned>(age / 3600U));
  }
  return true;
}

void format_uptime(uint32_t seconds, char* out, size_t out_size) {
  if (out == nullptr || out_size == 0) {
    return;
  }
  const uint32_t days = seconds / 86400U;
  const uint32_t hours = (seconds % 86400U) / 3600U;
  const uint32_t minutes = (seconds % 3600U) / 60U;
  if (days > 0) {
    std::snprintf(out, out_size, "%u д %u ч",
                  static_cast<unsigned>(days),
                  static_cast<unsigned>(hours));
  } else if (hours > 0) {
    std::snprintf(out, out_size, "%u ч %02u мин",
                  static_cast<unsigned>(hours),
                  static_cast<unsigned>(minutes));
  } else {
    std::snprintf(out, out_size, "%u мин", static_cast<unsigned>(minutes));
  }
}

UiColorRole aqi_role(int aqi) {
  if (aqi < 0) return UiColorRole::Muted;
  if (aqi <= 50) return UiColorRole::Green;
  if (aqi <= 100) return UiColorRole::Amber;
  if (aqi <= 150) return UiColorRole::AqiOrange;
  if (aqi <= 200) return UiColorRole::Red;
  return UiColorRole::AqiViolet;
}

const char* aqi_text(int aqi) {
  if (aqi < 0) {
    return "Нет данных";
  }
  if (aqi <= 50) {
    return "Хорошо";
  }
  if (aqi <= 100) {
    return "Умеренно";
  }
  if (aqi <= 150) {
    return "Вредно";
  }
  if (aqi <= 200) {
    return "Плохо";
  }
  return "Опасно";
}

UiColorRole pm25_role(int pm25) {
  if (pm25 < 0) return UiColorRole::Muted;
  if (pm25 <= 35) return UiColorRole::Green;
  if (pm25 <= 55) return UiColorRole::Amber;
  if (pm25 <= 150) return UiColorRole::AqiOrange;
  return UiColorRole::Red;
}

}  // namespace ui
}  // namespace tablo
