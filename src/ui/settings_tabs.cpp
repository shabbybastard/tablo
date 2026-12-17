#include "settings_tabs.h"

#include <cstdint>

#include "theme.h"
#include "ui_theme.h"
#include "widgets.h"

namespace tablo {
namespace ui {
namespace {

void tab_cb(lv_event_t* event) {
  // A tab switch is a full-screen LVGL redraw. Ignore accidental double taps
  // so they cannot queue two redraws back to back.
  static uint32_t last_tab_ms = 0;
  const uint32_t now = lv_tick_get();
  if (last_tab_ms != 0 && lv_tick_elaps(last_tab_ms) < 220U) {
    return;
  }
  last_tab_ms = now;
  const int tab = static_cast<int>(
      reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
  ui_show_settings_tab(tab);
}

}  // namespace

void settings_tabs_create(lv_obj_t* parent, int active) {
  /* Segmented pill: one elevated track, four equal buttons, active tinted. */
  lv_obj_t* bar = make_flex_row(parent, UI_TABS_GAP);
  lv_obj_set_size(bar, LV_PCT(100), UI_TABS_H);
  set_bg_role(bar, UiColorRole::PanelAlt);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(bar, UI_RADIUS_FULL, 0);
  lv_obj_set_style_pad_all(bar, UI_TABS_PAD, 0);
  lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_START);

  static const char* const kLabels[4] = {"Основные", "Локальные",
                                         "Устройство", "Внешние"};
  for (int i = 0; i < 4; ++i) {
    lv_obj_t* button = lv_button_create(bar);
    lv_obj_remove_style_all(button);
    lv_obj_set_style_radius(button, UI_RADIUS_FULL, 0);
    if (i == active) {
      set_bg_role(button, UiColorRole::AccentTint);
      lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    } else {
      lv_obj_set_style_bg_opa(button, LV_OPA_TRANSP, 0);
      set_bg_role(button, UiColorRole::PanelAlt, LV_STATE_PRESSED);
      lv_obj_set_style_bg_opa(button, LV_OPA_COVER, LV_STATE_PRESSED);
    }
    remove_flags(button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_width(button, 0);
    lv_obj_set_height(button, UI_TAB_H);
    lv_obj_set_flex_grow(button, 1);
    lv_obj_set_ext_click_area(button, UI_TAB_HIT_PAD);
    lv_obj_add_event_cb(button, tab_cb, LV_EVENT_CLICKED,
                        reinterpret_cast<void*>(static_cast<intptr_t>(i)));

    lv_obj_t* label = make_label(button, kLabels[i], nullptr);
    lv_obj_set_style_text_font(label, UI_FONT_BODY, 0);
    set_text_role(label, i == active ? UiColorRole::Accent
                                    : UiColorRole::Muted);
    lv_obj_center(label);
  }
}

}  // namespace ui
}  // namespace tablo
