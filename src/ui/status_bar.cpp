#include "status_bar.h"

#include <cstdio>

#include "core/version.h"
#include "fonts/fonts.h"
#include "settings_tabs.h"
#include "theme.h"
#include "ui_theme.h"
#include "widgets.h"

namespace tablo {
namespace ui {
namespace {

lv_obj_t* make_round_back_button(lv_obj_t* parent, lv_event_cb_t back_cb,
                                lv_obj_t** label_out = nullptr) {
  lv_obj_t* button = lv_button_create(parent);
  lv_obj_remove_style_all(button);
  lv_obj_add_style(button, &theme().button_ghost, 0);
  lv_obj_add_style(button, &theme().button_ghost_pressed, LV_STATE_PRESSED);
  lv_obj_set_style_radius(button, UI_RADIUS_FULL, 0);
  lv_obj_set_style_radius(button, UI_RADIUS_FULL, LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(button, 0, 0);
  lv_obj_set_size(button, UI_HEADER_H, UI_HEADER_H);
  remove_flags(button, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_ext_click_area(button, UI_GEAR_HIT);
  if (back_cb != nullptr) {
    lv_obj_add_event_cb(button, back_cb, LV_EVENT_CLICKED, nullptr);
  }

  lv_obj_t* arrow = make_label(button, "←", nullptr);
  lv_obj_set_style_text_font(arrow, UI_FONT_BODY, 0);
  set_text_role(arrow, UiColorRole::Text);
  lv_obj_center(arrow);
  if (label_out != nullptr) *label_out = arrow;
  return button;
}

void clear_children(lv_obj_t* obj) {
  if (obj == nullptr) return;
  while (lv_obj_get_child_count(obj) > 0) {
    lv_obj_delete(lv_obj_get_child(obj, 0));
  }
}

}  // namespace

void status_bar_create(StatusBar& bar, lv_obj_t* parent, const char* menu_text,
                       lv_event_cb_t menu_cb, lv_event_cb_t version_cb,
                       bool menu_right) {
  lv_obj_t* root = lv_obj_create(parent);
  lv_obj_remove_style_all(root);
  remove_flags(root, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scrollbar_mode(root, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_size(root, LV_PCT(100), UI_HEADER_H);
  lv_obj_set_layout(root, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(root, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(root, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_all(root, 0, 0);
  bar.root = root;

  /* Left: back button (sub-screens) or nothing, brand and version. */
  lv_obj_t* left = make_flex_row(root, UI_GAP);
  lv_obj_set_width(left, 0);
  lv_obj_set_flex_grow(left, 1);
  lv_obj_set_flex_align(left, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);

  bar.brand = make_label(left, "tablo", nullptr);
  lv_obj_set_style_text_font(bar.brand, UI_FONT_BODY, 0);
  set_text_role(bar.brand, UiColorRole::Muted);
  lv_obj_set_size(bar.brand, LV_SIZE_CONTENT, LV_SIZE_CONTENT);

  bar.version = make_label(left, "v" FW_VERSION, nullptr);
  lv_obj_set_style_text_font(bar.version, UI_FONT_CAPTION, 0);
  set_text_role(bar.version, UiColorRole::MutedDim);
  lv_obj_set_size(bar.version, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_add_flag(bar.version, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_ext_click_area(bar.version, UI_VERSION_HIT_PAD);
  if (version_cb != nullptr) {
    lv_obj_add_event_cb(bar.version, version_cb, LV_EVENT_CLICKED, nullptr);
  }

  /* Centre: page indicator (filled by status_bar_set_page on home screens). */
  bar.pages = make_flex_row(root, UI_PAGE_GAP);
  lv_obj_set_width(bar.pages, LV_SIZE_CONTENT);
  lv_obj_set_flex_align(bar.pages, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);

  /* Right: equal-width wrapper keeps the page indicator centred. */
  lv_obj_t* right = make_flex_row(root, 0);
  lv_obj_set_width(right, 0);
  lv_obj_set_flex_grow(right, 1);
  lv_obj_set_flex_align(right, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_END);

  if (!menu_right) {
    bar.menu_button =
        make_round_back_button(right, menu_cb, &bar.menu_label);
  } else {
    bar.menu_button = lv_button_create(right);
    lv_obj_remove_style_all(bar.menu_button);
    lv_obj_set_style_shadow_width(bar.menu_button, 0, 0);
    lv_obj_set_size(bar.menu_button, UI_HEADER_H, UI_HEADER_H);
    remove_flags(bar.menu_button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_ext_click_area(bar.menu_button, UI_GEAR_HIT);
    if (menu_cb != nullptr) {
      lv_obj_add_event_cb(bar.menu_button, menu_cb, LV_EVENT_CLICKED, nullptr);
    }
    bar.menu_label = make_label(bar.menu_button, menu_text, nullptr);
    lv_obj_set_style_text_font(bar.menu_label, UI_FONT_ICON_28, 0);
    set_text_role(bar.menu_label, UiColorRole::Muted);
    lv_obj_center(bar.menu_label);
  }
}

void status_bar_set_page(StatusBar& bar, int page_index, int page_count) {
  if (bar.pages == nullptr) return;
  clear_children(bar.pages);
  if (page_count <= 1) return;
  for (int i = 0; i < page_count; ++i) {
    lv_obj_t* dot = lv_obj_create(bar.pages);
    lv_obj_remove_style_all(dot);
    remove_flags(dot, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(dot, UI_RADIUS_FULL, 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    const bool active = i == page_index;
    lv_obj_set_size(dot, active ? UI_PAGE_PILL_W : UI_PAGE_DOT, UI_PAGE_DOT);
    set_bg_role(dot, active ? UiColorRole::Text : UiColorRole::MutedDim);
  }
}

void status_bar_update(StatusBar& bar, const AppState& state) {
  char buffer[32];

  const char* version =
      state.fw_version[0] != '\0' ? state.fw_version : tablo::kFwVersion;
  std::snprintf(buffer, sizeof(buffer), "v%s", version);
  set_label_text(bar.version, buffer);

  const bool update_available = state.ota.available || state.ota.downloading;
  set_text_role_if_changed(bar.version,
                           update_available ? UiColorRole::Red
                                            : UiColorRole::MutedDim);
  set_text_font_if_changed(bar.version,
                           update_available ? UI_FONT_CAPTION_BOLD
                                            : UI_FONT_CAPTION);
}

void ui_header_main(StatusBar& bar, lv_obj_t* parent, lv_event_cb_t menu_cb,
                    lv_event_cb_t version_cb) {
  status_bar_create(bar, parent, "⚙", menu_cb, version_cb, true);
}

void ui_header_tabs(StatusBar& bar, lv_obj_t* parent, lv_event_cb_t back_cb,
                    lv_event_cb_t version_cb, int active_tab) {
  status_bar_create(bar, parent, "←", back_cb, version_cb, false);
  settings_tabs_create(parent, active_tab);
}

lv_obj_t* ui_header_sub(lv_obj_t* parent, const char* title,
                        lv_event_cb_t back_cb, lv_obj_t** button_out) {
  lv_obj_t* root = make_flex_row(parent, UI_GAP);
  lv_obj_set_size(root, LV_PCT(100), UI_HEADER_H);
  lv_obj_set_flex_align(root, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);

  lv_obj_t* label = make_label(root, title, nullptr);
  lv_obj_set_style_text_font(label, UI_FONT_BODY, 0);
  set_text_role(label, UiColorRole::Text);
  lv_obj_set_width(label, 0);
  lv_obj_set_flex_grow(label, 1);
  lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);

  lv_obj_t* button = make_round_back_button(root, back_cb);
  if (button_out != nullptr) *button_out = button;
  return root;
}

}  // namespace ui
}  // namespace tablo
