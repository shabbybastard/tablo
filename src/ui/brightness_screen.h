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
  bool syncing = false;
};

void brightness_screen_create(BrightnessScreen& screen,
                              lv_event_cb_t back_cb);
void brightness_screen_update(BrightnessScreen& screen,
                              const AppState& state);

}  // namespace ui
}  // namespace tablo
