#pragma once

#include <cstddef>
#include <cstdint>

#include <lvgl.h>

#include "core/app_state.h"

namespace tablo {
namespace ui {

enum class BrightnessMode : uint8_t {
  Day = 0,
  Evening,
  Night,
  Count,
};

/** One mode row: caption value, slider and the last requested percentage. */
struct BrightnessControl {
  lv_obj_t* slider = nullptr;
  lv_obj_t* value = nullptr;
  bool override = false;
  uint8_t desired = 0;
  uint32_t until = 0;
};

/** Screen with separate backlight levels for day, evening and night. */
struct BrightnessScreen {
  lv_obj_t* screen = nullptr;
  lv_obj_t* back_button = nullptr;
  BrightnessControl controls[static_cast<size_t>(BrightnessMode::Count)];
  lv_obj_t* pwm_value = nullptr;
  lv_obj_t* min_duty_value = nullptr;
  uint16_t backlight_pwm_hz = 1000;
  uint8_t backlight_min_duty = 14;
  void* choice_modal = nullptr;
  bool syncing = false;
};

void brightness_screen_create(BrightnessScreen& screen,
                              lv_event_cb_t back_cb);
void brightness_screen_update(BrightnessScreen& screen,
                              const AppState& state);
void brightness_close_modal(BrightnessScreen& screen);

#ifdef TABLO_UI_TEST
void brightness_open_choice_for_test(BrightnessScreen& screen, int kind);
bool brightness_choice_visible_for_test(const BrightnessScreen& screen);
void brightness_choice_select_for_test(BrightnessScreen& screen, int index);
void brightness_choice_save_for_test(BrightnessScreen& screen);
void brightness_choice_cancel_for_test(BrightnessScreen& screen);
#endif

}  // namespace ui
}  // namespace tablo
