#include "brightness_screen.h"

#include <cstddef>
#include <cstdio>

#include "core/platform.h"
#include "theme.h"
#include "widgets.h"

namespace tablo {
namespace ui {
namespace {

constexpr uint32_t kOverrideMs = 3000U;

size_t mode_index(BrightnessMode mode) {
  return static_cast<size_t>(mode);
}

const char* mode_title(BrightnessMode mode) {
  switch (mode) {
    case BrightnessMode::Day:
      return "День";
    case BrightnessMode::Evening:
      return "Вечер";
    case BrightnessMode::Night:
      return "Ночь";
    default:
      return "";
  }
}

uint8_t clamp_brightness(uint8_t value) {
  return clamp_brightness_percent(value);
}

void set_value_text(BrightnessControl& control, uint8_t percent) {
  char buffer[8];
  std::snprintf(buffer, sizeof(buffer), "%u%%",
                static_cast<unsigned>(percent));
  set_label_text(control.value, buffer);
}

void slider_changed_cb(lv_event_t* event) {
  auto* screen = static_cast<BrightnessScreen*>(lv_event_get_user_data(event));
  if (screen == nullptr || screen->syncing) {
    return;
  }
  lv_obj_t* target = lv_event_get_target_obj(event);
  for (size_t i = 0; i < mode_index(BrightnessMode::Count); ++i) {
    BrightnessControl& control = screen->controls[i];
    if (control.slider != target) {
      continue;
    }
    const uint8_t percent = clamp_brightness(
        static_cast<uint8_t>(lv_slider_get_value(control.slider)));
    control.desired = percent;
    control.override = true;
    control.until = lv_tick_get();
    set_value_text(control, percent);

    if (i == mode_index(BrightnessMode::Day)) {
      platform().setBrightness(percent);
    } else {
      platform().setScheduleBrightness(
          screen->controls[mode_index(BrightnessMode::Evening)].desired,
          screen->controls[mode_index(BrightnessMode::Night)].desired);
    }
    return;
  }
}

void add_mode_row(lv_obj_t* panel, int32_t y, BrightnessMode mode,
                  BrightnessScreen& screen) {
  BrightnessControl& control = screen.controls[mode_index(mode)];
  const uint8_t initial = mode == BrightnessMode::Day
                              ? 80
                              : (mode == BrightnessMode::Evening ? 48 : 20);
  control.desired = initial;

  lv_obj_t* caption = make_label(panel, mode_title(mode), &theme().text18);
  lv_obj_set_pos(caption, 20, y);
  lv_obj_set_size(caption, 220, 26);

  control.value = make_label(panel, "80%", &theme().accent18);
  lv_obj_set_pos(control.value, 280, y);
  lv_obj_set_size(control.value, 156, 26);
  lv_obj_set_style_text_align(control.value, LV_TEXT_ALIGN_RIGHT, 0);

  control.slider = lv_slider_create(panel);
  lv_obj_set_pos(control.slider, 20, y + 38);
  lv_obj_set_size(control.slider, 416, 8);
  lv_slider_set_range(control.slider, 0, 100);
  lv_slider_set_value(control.slider, initial, LV_ANIM_OFF);
  lv_obj_add_style(control.slider, &theme().slider_track, LV_PART_MAIN);
  lv_obj_add_style(control.slider, &theme().slider_indicator,
                   LV_PART_INDICATOR);
  lv_obj_add_style(control.slider, &theme().slider_knob, LV_PART_KNOB);
  lv_obj_add_event_cb(control.slider, slider_changed_cb,
                      LV_EVENT_VALUE_CHANGED, &screen);

  set_value_text(control, initial);
}

uint8_t state_brightness(const AppState& state, BrightnessMode mode) {
  switch (mode) {
    case BrightnessMode::Day:
      return state.brightness;
    case BrightnessMode::Evening:
      return state.evening_brightness;
    case BrightnessMode::Night:
      return state.night_brightness;
    default:
      return state.brightness;
  }
}

void sync_control(BrightnessScreen& screen, BrightnessControl& control,
                  uint8_t current) {
  current = clamp_brightness(current);
  if (control.override) {
    if (current == control.desired ||
        lv_tick_elaps(control.until) > kOverrideMs) {
      control.override = false;
    }
  }
  if (control.override) {
    return;
  }
  if (!lv_slider_is_dragged(control.slider) &&
      lv_slider_get_value(control.slider) != current) {
    screen.syncing = true;
    lv_slider_set_value(control.slider, current, LV_ANIM_OFF);
    screen.syncing = false;
  }
  if (!lv_slider_is_dragged(control.slider)) {
    control.desired = current;
    set_value_text(control, current);
  }
}

}  // namespace

void brightness_screen_create(BrightnessScreen& s, lv_event_cb_t back_cb) {
  lv_obj_t* scr = lv_obj_create(nullptr);
  lv_obj_remove_style_all(scr);
  lv_obj_add_style(scr, &theme().screen, 0);
  remove_flags(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_scrollbar_mode(scr, LV_SCROLLBAR_MODE_OFF);
  s.screen = scr;

  lv_obj_t* title = make_label(scr, "Яркость по времени", &theme().text28);
  lv_obj_set_pos(title, 14, 12);
  lv_obj_set_size(title, 330, 38);
  lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);

  s.back_button = lv_button_create(scr);
  lv_obj_remove_style_all(s.back_button);
  lv_obj_add_style(s.back_button, &theme().button_ghost, 0);
  lv_obj_add_style(s.back_button, &theme().button_ghost_pressed,
                   LV_STATE_PRESSED);
  lv_obj_set_pos(s.back_button, 352, 12);
  lv_obj_set_size(s.back_button, 114, 34);
  lv_obj_set_style_shadow_width(s.back_button, 0, 0);
  remove_flags(s.back_button, LV_OBJ_FLAG_SCROLLABLE);
  if (back_cb != nullptr) {
    lv_obj_add_event_cb(s.back_button, back_cb, LV_EVENT_CLICKED, nullptr);
  }

  lv_obj_t* back_label = make_label(s.back_button, "Назад", &theme().muted14);
  lv_obj_set_size(back_label, 108, 20);
  lv_obj_set_style_text_align(back_label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(back_label);

  lv_obj_t* subtitle = make_label(scr, "День, вечер и ночь", &theme().muted14);
  lv_obj_set_pos(subtitle, 14, 54);
  lv_obj_set_size(subtitle, 452, 20);
  lv_label_set_long_mode(subtitle, LV_LABEL_LONG_MODE_DOTS);

  lv_obj_t* panel = make_card(scr, 12, 82, 456, 326);

  add_mode_row(panel, 18, BrightnessMode::Day, s);
  make_divider(panel, 20, 90, 416);
  add_mode_row(panel, 110, BrightnessMode::Evening, s);
  make_divider(panel, 20, 182, 416);
  add_mode_row(panel, 202, BrightnessMode::Night, s);
  make_divider(panel, 20, 274, 416);

  lv_obj_t* hint =
      make_label(panel,
                 "0% - выключить, 1-100% - яркость. Коснитесь экрана или откройте веб.",
                 &theme().muted14);
  lv_obj_set_pos(hint, 20, 284);
  lv_obj_set_size(hint, 416, 32);
  lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);
}

void brightness_screen_update(BrightnessScreen& s, const AppState& state) {
  if (s.screen == nullptr) {
    return;
  }
  for (size_t i = 0; i < mode_index(BrightnessMode::Count); ++i) {
    const BrightnessMode mode = static_cast<BrightnessMode>(i);
    sync_control(s, s.controls[i], state_brightness(state, mode));
  }
}

}  // namespace ui
}  // namespace tablo
