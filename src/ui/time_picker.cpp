#include "time_picker.h"

#include <cstddef>
#include <cstdio>

#include "theme.h"
#include "ui_theme.h"
#include "widgets.h"

namespace tablo {
namespace ui {
namespace {

constexpr uint16_t kMinutesPerDay = 24U * 60U;
constexpr int32_t kTimeRollerHeight = 152;

void build_options(char* out, size_t cap, int count, int step) {
  if (out == nullptr || cap == 0) {
    return;
  }
  size_t used = 0;
  out[0] = '\0';
  for (int i = 0; i < count; ++i) {
    const size_t left = cap - used;
    const int written = std::snprintf(out + used, left,
                                      i == 0 ? "%02d" : "\n%02d", i * step);
    if (written < 0 || static_cast<size_t>(written) >= left) {
      out[used] = '\0';
      return;
    }
    used += static_cast<size_t>(written);
  }
}

void cancel_cb(lv_event_t* event) {
  auto* picker = static_cast<TimePicker*>(lv_event_get_user_data(event));
  if (picker != nullptr) {
    time_picker_hide(*picker);
  }
}

void apply_cb(lv_event_t* event) {
  auto* picker = static_cast<TimePicker*>(lv_event_get_user_data(event));
  if (picker == nullptr || !picker->visible || picker->apply_cb == nullptr) {
    return;
  }
  const uint16_t minutes = time_picker_minutes(*picker);
  const char* error = picker->apply_cb(picker->apply_user_data, minutes);
  if (error != nullptr && error[0] != '\0') {
    time_picker_set_error(*picker, error);
    return;
  }
  time_picker_set_error(*picker, nullptr);
  time_picker_hide(*picker);
}

void roller_changed_cb(lv_event_t* event) {
  auto* picker = static_cast<TimePicker*>(lv_event_get_user_data(event));
  if (picker != nullptr) {
    time_picker_set_error(*picker, nullptr);
  }
}

/** Caption above a roller, centred over the wheel. */
lv_obj_t* make_wheel_caption(lv_obj_t* parent, const char* text) {
  lv_obj_t* caption = make_caption(parent, text);
  lv_obj_set_width(caption, LV_PCT(100));
  lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0);
  return caption;
}

}  // namespace

void time_picker_create(TimePicker& p) {
  UiModal base = ui_modal_open(true, false);
  p.overlay = base.overlay;
  p.panel = base.panel;

  p.title = make_label(p.panel, "Время", nullptr);
  lv_obj_set_style_text_font(p.title, UI_FONT_METRIC, 0);
  set_text_role(p.title, UiColorRole::Text);
  lv_obj_set_style_text_align(p.title, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_size(p.title, LV_PCT(100), UI_METRIC_LINE_H);
  lv_label_set_long_mode(p.title, LV_LABEL_LONG_MODE_DOTS);

  lv_obj_t* subtitle = make_caption(p.panel, "Время переключения");
  lv_obj_set_width(subtitle, LV_PCT(100));
  lv_obj_set_style_text_align(subtitle, LV_TEXT_ALIGN_CENTER, 0);

  /* Two rollers in one flex row with the colon centred between them. */
  lv_obj_t* wheels = make_flex_row(p.panel, UI_INNER_PAD);
  lv_obj_set_width(wheels, LV_PCT(100));
  lv_obj_set_flex_align(wheels, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END,
                        LV_FLEX_ALIGN_START);

  lv_obj_t* hours_column = make_flex_column(wheels, UI_GAP_INLINE);
  lv_obj_set_flex_grow(hours_column, 1);
  make_wheel_caption(hours_column, "ЧАСЫ");

  char hours[96];
  char minutes[192];
  build_options(hours, sizeof(hours), 24, 1);
  build_options(minutes, sizeof(minutes), 60, 1);

  p.hour_roller = ui_roller(hours_column, hours, 0, 3);
  lv_obj_set_size(p.hour_roller, LV_PCT(100), kTimeRollerHeight);
  lv_obj_add_event_cb(p.hour_roller, roller_changed_cb, LV_EVENT_VALUE_CHANGED,
                      &p);

  lv_obj_t* colon_column = make_flex_column(wheels, UI_GAP_INLINE);
  lv_obj_set_size(colon_column, LV_SIZE_CONTENT, kTimeRollerHeight);
  lv_obj_set_flex_align(colon_column, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t* colon = make_label(colon_column, ":", nullptr);
  lv_obj_set_style_text_font(colon, UI_FONT_METRIC, 0);
  set_text_role(colon, UiColorRole::Muted);
  lv_obj_set_size(colon, LV_SIZE_CONTENT, LV_SIZE_CONTENT);

  lv_obj_t* minutes_column = make_flex_column(wheels, UI_GAP_INLINE);
  lv_obj_set_flex_grow(minutes_column, 1);
  make_wheel_caption(minutes_column, "МИНУТЫ");

  p.minute_roller = ui_roller(minutes_column, minutes, 0, 3);
  lv_obj_set_size(p.minute_roller, LV_PCT(100), kTimeRollerHeight);
  lv_obj_add_event_cb(p.minute_roller, roller_changed_cb,
                      LV_EVENT_VALUE_CHANGED, &p);

  p.error = make_label(p.panel, "", nullptr);
  lv_obj_set_style_text_font(p.error, UI_FONT_CAPTION, 0);
  set_text_role(p.error, UiColorRole::Red);
  lv_obj_set_style_text_align(p.error, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_width(p.error, LV_PCT(100));
  lv_label_set_long_mode(p.error, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_add_flag(p.error, LV_OBJ_FLAG_HIDDEN);

  lv_obj_t* buttons = ui_btn_row(p.panel);
  p.cancel_button = ui_button(buttons, "Отмена", false, cancel_cb, &p);
  p.apply_button = ui_button(buttons, "Готово", true, apply_cb, &p);
}

void time_picker_show(TimePicker& p, const char* title, uint16_t minutes,
                      TimePickerApplyCb apply_cb, void* apply_user_data) {
  if (p.overlay == nullptr) {
    return;
  }
  if (minutes >= kMinutesPerDay) {
    minutes = 0;
  }

  p.apply_cb = apply_cb;
  p.apply_user_data = apply_user_data;

  set_label_text(p.title, title != nullptr && title[0] != '\0' ? title
                                                               : "Время");
  time_picker_set_error(p, nullptr);

  lv_roller_set_selected(p.hour_roller,
                         static_cast<uint32_t>(minutes / 60U), LV_ANIM_OFF);
  lv_roller_set_selected(p.minute_roller,
                         static_cast<uint32_t>(minutes % 60U), LV_ANIM_OFF);

  remove_flags(p.overlay, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_to_index(p.overlay, -1);
  p.visible = true;
}

void time_picker_hide(TimePicker& p) {
  if (p.overlay == nullptr) {
    return;
  }
  lv_obj_add_flag(p.overlay, LV_OBJ_FLAG_HIDDEN);
  p.visible = false;
  p.apply_cb = nullptr;
  p.apply_user_data = nullptr;
}

void time_picker_set_error(TimePicker& p, const char* message) {
  if (p.error == nullptr) {
    return;
  }
  if (message != nullptr && message[0] != '\0') {
    set_label_text_safe(p.error, message);
    remove_flags(p.error, LV_OBJ_FLAG_HIDDEN);
  } else {
    set_label_text(p.error, "");
    lv_obj_add_flag(p.error, LV_OBJ_FLAG_HIDDEN);
  }
}

uint16_t time_picker_minutes(const TimePicker& p) {
  if (p.hour_roller == nullptr || p.minute_roller == nullptr) {
    return 0;
  }
  uint32_t hour = lv_roller_get_selected(p.hour_roller);
  uint32_t slot = lv_roller_get_selected(p.minute_roller);
  if (hour > 23U) {
    hour = 23U;
  }
  if (slot > 59U) {
    slot = 59U;
  }
  return static_cast<uint16_t>(hour * 60U + slot);
}

}  // namespace ui
}  // namespace tablo
