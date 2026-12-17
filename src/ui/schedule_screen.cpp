#include "schedule_screen.h"

#include <cstdio>

#include "core/platform.h"
#include "status_bar.h"
#include "theme.h"
#include "ui_theme.h"
#include "widgets.h"

namespace tablo {
namespace ui {
namespace {

constexpr uint32_t kOverrideMs = 3000U;
constexpr int32_t kTimeValueWidth = 92;
constexpr int32_t kTimeRowHeight = 48;

bool same_times(const NightSchedule& a, const NightSchedule& b) {
  return a.evening_min == b.evening_min && a.night_min == b.night_min &&
         a.day_min == b.day_min;
}

const char* field_title(ScheduleField field) {
  switch (field) {
    case ScheduleField::Evening:
      return "Вечер";
    case ScheduleField::Night:
      return "Ночь";
    case ScheduleField::Day:
      return "День";
  }
  return "Время";
}

uint16_t field_minutes(const NightSchedule& schedule, ScheduleField field) {
  switch (field) {
    case ScheduleField::Evening:
      return schedule.evening_min;
    case ScheduleField::Night:
      return schedule.night_min;
    case ScheduleField::Day:
      return schedule.day_min;
  }
  return 0;
}

void set_field_minutes(NightSchedule& schedule, ScheduleField field,
                       uint16_t minutes) {
  switch (field) {
    case ScheduleField::Evening:
      schedule.evening_min = minutes;
      break;
    case ScheduleField::Night:
      schedule.night_min = minutes;
      break;
    case ScheduleField::Day:
      schedule.day_min = minutes;
      break;
  }
}

lv_obj_t* field_label(const ScheduleScreen& screen, ScheduleField field) {
  switch (field) {
    case ScheduleField::Evening:
      return screen.evening_value;
    case ScheduleField::Night:
      return screen.night_value;
    case ScheduleField::Day:
      return screen.day_value;
  }
  return nullptr;
}

const char* mode_title(DisplayMode mode) {
  switch (mode) {
    case DisplayMode::Day:
      return "день";
    case DisplayMode::Evening:
      return "вечер";
    case DisplayMode::Night:
      return "ночь";
  }
  return "день";
}

void set_hidden(lv_obj_t* object, bool hidden) {
  if (object == nullptr) {
    return;
  }
  if (hidden) {
    lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
  } else {
    remove_flags(object, LV_OBJ_FLAG_HIDDEN);
  }
}

const char* apply_time_cb(void* user_data, uint16_t minutes);

void open_picker(ScheduleScreen& screen, ScheduleField field) {
  screen.editing = field;
  time_picker_show(screen.picker, field_title(field),
                   field_minutes(screen.schedule, field), apply_time_cb,
                   &screen);
}

const char* apply_time_cb(void* user_data, uint16_t minutes) {
  auto* screen = static_cast<ScheduleScreen*>(user_data);
  if (screen == nullptr) {
    return "Не удалось сохранить время.";
  }

  NightSchedule updated = screen->schedule;
  set_field_minutes(updated, screen->editing, minutes);
  if (!night_schedule_valid(updated)) {
    return "Порядок: день < вечер < ночь.";
  }

  screen->schedule = updated;
  screen->values_override = true;
  screen->values_desired = updated;
  screen->values_until = lv_tick_get();

  char text[8];
  format_hhmm(minutes, text, sizeof(text));
  set_label_text(field_label(*screen, screen->editing), text);
  set_hidden(screen->warning, true);

  platform().setNightSchedule(updated);
  return nullptr;
}

void evening_clicked_cb(lv_event_t* event) {
  auto* screen = static_cast<ScheduleScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) {
    open_picker(*screen, ScheduleField::Evening);
  }
}

void night_clicked_cb(lv_event_t* event) {
  auto* screen = static_cast<ScheduleScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) {
    open_picker(*screen, ScheduleField::Night);
  }
}

void day_clicked_cb(lv_event_t* event) {
  auto* screen = static_cast<ScheduleScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) {
    open_picker(*screen, ScheduleField::Day);
  }
}

void auto_changed_cb(lv_event_t* event) {
  auto* screen = static_cast<ScheduleScreen*>(lv_event_get_user_data(event));
  if (screen == nullptr || screen->auto_switch == nullptr ||
      screen->syncing_switch) {
    return;
  }

  const bool enabled =
      lv_obj_has_state(screen->auto_switch, LV_STATE_CHECKED);
  NightSchedule updated = screen->schedule;
  updated.enabled = enabled;

  screen->schedule = updated;
  screen->auto_override = true;
  screen->auto_desired = enabled;
  screen->auto_until = lv_tick_get();
  platform().setNightSchedule(updated);
}

/* ----------------------------------------------------------- flex helpers */

lv_obj_t* make_time_row(lv_obj_t* parent, const char* title,
                        lv_event_cb_t callback, ScheduleScreen& screen,
                        lv_obj_t** value_out) {
  lv_obj_t* value = nullptr;
  lv_obj_t* row = ui_list_row(parent, title, nullptr, callback, &screen,
                              &value, nullptr, nullptr, true);
  lv_obj_set_height(row, kTimeRowHeight);
  if (value != nullptr) {
    lv_obj_set_size(value, kTimeValueWidth, LV_SIZE_CONTENT);
    if (value_out != nullptr) *value_out = value;
  }
  return row;
}

}  // namespace

void schedule_screen_create(ScheduleScreen& s, lv_event_cb_t back_cb) {
  lv_obj_t* scr = ui_screen();
  s.screen = scr;

  ui_header_sub(scr, "Расписание", back_cb, &s.back_button);

  /* Settings card. */
  lv_obj_t* panel = ui_card(scr);
  lv_obj_set_width(panel, LV_PCT(100));
  lv_obj_set_flex_grow(panel, 1);

  lv_obj_t* auto_row = make_flex_row(panel, UI_GAP);
  lv_obj_set_flex_align(auto_row, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
  make_caption(auto_row, "АВТО ПО ВРЕМЕНИ");

  s.auto_switch = ui_switch(auto_row);
  lv_obj_add_event_cb(s.auto_switch, auto_changed_cb, LV_EVENT_VALUE_CHANGED,
                      &s);
  if (s.schedule.enabled) {
    s.syncing_switch = true;
    lv_obj_add_state(s.auto_switch, LV_STATE_CHECKED);
    s.syncing_switch = false;
  }

  lv_obj_t* auto_hint = make_caption(panel, "Вечер, ночь и день по часам");
  lv_obj_set_width(auto_hint, LV_PCT(100));
  lv_label_set_long_mode(auto_hint, LV_LABEL_LONG_MODE_DOTS);

  lv_obj_t* rows = make_flex_column(panel, UI_GAP_INLINE);
  lv_obj_set_width(rows, LV_PCT(100));
  s.evening_row = make_time_row(rows, "Вечер", evening_clicked_cb, s,
                                &s.evening_value);
  s.night_row =
      make_time_row(rows, "Ночь", night_clicked_cb, s, &s.night_value);
  s.day_row = make_time_row(rows, "День", day_clicked_cb, s, &s.day_value);

  time_picker_create(s.picker);

  char initial[8];
  format_hhmm(s.schedule.evening_min, initial, sizeof(initial));
  set_label_text(s.evening_value, initial);
  format_hhmm(s.schedule.night_min, initial, sizeof(initial));
  set_label_text(s.night_value, initial);
  format_hhmm(s.schedule.day_min, initial, sizeof(initial));
  set_label_text(s.day_value, initial);

  ui_spacer(panel);

  s.status = make_label(panel, "Сейчас: день", nullptr);
  lv_obj_set_style_text_font(s.status, UI_FONT_BODY, 0);
  set_text_role(s.status, UiColorRole::Muted);
  lv_obj_set_width(s.status, LV_PCT(100));
  lv_label_set_long_mode(s.status, LV_LABEL_LONG_MODE_DOTS);

  s.warning = make_label(panel, "", nullptr);
  lv_obj_set_style_text_font(s.warning, UI_FONT_CAPTION, 0);
  set_text_role(s.warning, UiColorRole::Amber);
  lv_obj_set_width(s.warning, LV_PCT(100));
  lv_label_set_long_mode(s.warning, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_add_flag(s.warning, LV_OBJ_FLAG_HIDDEN);

  lv_obj_t* footer =
      make_caption(scr, "Вечер и ночь снижают яркость экрана.");
  lv_obj_set_width(footer, LV_PCT(100));
  lv_obj_set_style_text_align(footer, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(footer, LV_LABEL_LONG_MODE_WRAP);
}

void schedule_screen_update(ScheduleScreen& s, const AppState& state) {
  if (s.screen == nullptr) {
    return;
  }

  NightSchedule effective = state.schedule;

  if (s.values_override) {
    if (same_times(state.schedule, s.values_desired) ||
        lv_tick_elaps(s.values_until) > kOverrideMs) {
      s.values_override = false;
    }
  }
  if (s.values_override) {
    effective.evening_min = s.values_desired.evening_min;
    effective.night_min = s.values_desired.night_min;
    effective.day_min = s.values_desired.day_min;
  }

  if (s.auto_override) {
    if (state.schedule.enabled == s.auto_desired ||
        lv_tick_elaps(s.auto_until) > kOverrideMs) {
      s.auto_override = false;
    }
  }
  if (s.auto_override) {
    effective.enabled = s.auto_desired;
  }

  s.schedule = effective;

  char buffer[8];
  format_hhmm(effective.evening_min, buffer, sizeof(buffer));
  set_label_text(s.evening_value, buffer);
  format_hhmm(effective.night_min, buffer, sizeof(buffer));
  set_label_text(s.night_value, buffer);
  format_hhmm(effective.day_min, buffer, sizeof(buffer));
  set_label_text(s.day_value, buffer);

  /* Do not pull the switch back while the state round-trip is in flight. */
  if (!s.auto_override &&
      !lv_obj_has_state(s.auto_switch, LV_STATE_PRESSED)) {
    const bool checked = lv_obj_has_state(s.auto_switch, LV_STATE_CHECKED);
    if (checked != effective.enabled) {
      s.syncing_switch = true;
      if (effective.enabled) {
        lv_obj_add_state(s.auto_switch, LV_STATE_CHECKED);
      } else {
        lv_obj_remove_state(s.auto_switch, LV_STATE_CHECKED);
      }
      s.syncing_switch = false;
    }
  }

  char status_buffer[32];
  std::snprintf(status_buffer, sizeof(status_buffer), "Сейчас: %s",
                mode_title(state.display_mode));
  set_label_text(s.status, status_buffer);

  if (!night_schedule_valid(effective)) {
    set_label_text(s.warning,
                   "Проверьте порядок: день < вечер < ночь.");
    set_hidden(s.warning, false);
  } else {
    set_hidden(s.warning, true);
  }

}

}  // namespace ui
}  // namespace tablo
