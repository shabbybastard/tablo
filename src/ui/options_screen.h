#pragma once

#include <cstdint>

#include <lvgl.h>

#include "core/app_state.h"
#include "status_bar.h"

namespace tablo {
namespace ui {

struct OptionsScreen {
  lv_obj_t* screen = nullptr;
  StatusBar status;

  lv_obj_t* timezone_value = nullptr;
  lv_obj_t* weather_switch = nullptr;
  lv_obj_t* date_format_value = nullptr;
  lv_obj_t* rotation_value = nullptr;
  lv_obj_t* note_switch = nullptr;
  lv_obj_t* wifi_value = nullptr;

  int timezone_hours = 3;
  DateFormat date_format = DateFormat::DayMonthWeekday;
  bool last_weather_enabled = false;
  bool last_note_enabled = false;
  void* choice = nullptr;
  void* rotation_modal = nullptr;
};

void options_create(OptionsScreen& options, lv_event_cb_t version_cb,
                    lv_event_cb_t menu_cb, lv_event_cb_t wifi_cb);
void options_update(OptionsScreen& options, const AppState& state);

void options_open_rotation(OptionsScreen& options);
bool options_rotation_modal_visible(const OptionsScreen& options);
void options_rotation_set_enabled(OptionsScreen& options, bool enabled);
void options_rotation_select(OptionsScreen& options, int index);
void options_rotation_save(OptionsScreen& options);
void options_rotation_cancel(OptionsScreen& options);
void options_close_modals(OptionsScreen& options);

#ifdef TABLO_UI_TEST
void options_open_timezone_for_test(OptionsScreen& options);
void options_open_date_format_for_test(OptionsScreen& options);
bool options_choice_visible_for_test(const OptionsScreen& options);
void options_choice_select_for_test(OptionsScreen& options, int index);
void options_save_choice_for_test(OptionsScreen& options);
void options_cancel_choice_for_test(OptionsScreen& options);
#endif

}  // namespace ui
}  // namespace tablo
