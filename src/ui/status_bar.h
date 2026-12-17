#pragma once

#include <cstdint>

#include <lvgl.h>

#include "core/app_state.h"

namespace tablo {
namespace ui {

struct StatusBar {
  lv_obj_t* root = nullptr;
  lv_obj_t* menu_button = nullptr;
  lv_obj_t* menu_label = nullptr;
  lv_obj_t* version = nullptr;
  lv_obj_t* brand = nullptr;
  lv_obj_t* pages = nullptr;
};

/**
 * Build the 32 px screen header: brand + version on the left, optional page
 * indicator in the centre and the menu button on the right.
 *
 * Home screens pass menu_right = true and later call status_bar_set_page().
 * Sub-screens pass menu_right = false to get a back button instead.
 */
void status_bar_create(StatusBar& bar, lv_obj_t* parent, const char* menu_text,
                       lv_event_cb_t menu_cb, lv_event_cb_t version_cb,
                       bool menu_right = false);
void status_bar_update(StatusBar& bar, const AppState& state);
/** Rebuild the centre page indicator (home screens only). */
void status_bar_set_page(StatusBar& bar, int page_index, int page_count);

/* ------------------------------------------------- navigation headers */

/** Level 1: brand+version, page indicator, gear. */
void ui_header_main(StatusBar& bar, lv_obj_t* parent, lv_event_cb_t menu_cb,
                    lv_event_cb_t version_cb);

/** Level 2: brand+version, back, and the segmented settings tab bar. */
void ui_header_tabs(StatusBar& bar, lv_obj_t* parent, lv_event_cb_t back_cb,
                    lv_event_cb_t version_cb, int active_tab);

/**
 * Level 3: section title on the left and the round 32x32 back button on the
 * right. Returns the header root; button_out receives the back button.
 */
lv_obj_t* ui_header_sub(lv_obj_t* parent, const char* title,
                        lv_event_cb_t back_cb,
                        lv_obj_t** button_out = nullptr);

/** Return to the dashboard from a sub-screen header. */
void ui_go_home();

}  // namespace ui
}  // namespace tablo
