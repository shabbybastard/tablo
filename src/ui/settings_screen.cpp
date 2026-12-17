#include "settings_screen.h"

#include <cstdio>

#include "core/platform.h"
#include "theme.h"
#include "ui_theme.h"
#include "widgets.h"

namespace tablo {
namespace ui {
namespace {

void brightness_changed_cb(lv_event_t* event) {
  auto* settings = static_cast<SettingsScreen*>(lv_event_get_user_data(event));
  if (settings == nullptr || settings->slider == nullptr ||
      settings->syncing_slider) {
    return;
  }
  int value = lv_slider_get_value(settings->slider);
  value = clamp_brightness_percent(static_cast<uint8_t>(value));
  char buffer[12];
  std::snprintf(buffer, sizeof(buffer), "%d", value);
  set_label_text(settings->brightness_value, buffer);

  settings->brightness_override = true;
  settings->brightness_desired = static_cast<uint8_t>(value);
  settings->brightness_until = lv_tick_get();
  platform().setBrightness(static_cast<uint8_t>(value));
}

void night_changed_cb(lv_event_t* event) {
  auto* settings = static_cast<SettingsScreen*>(lv_event_get_user_data(event));
  if (settings == nullptr || settings->night_switch == nullptr ||
      settings->syncing_switch) {
    return;
  }
  const bool enabled =
      lv_obj_has_state(settings->night_switch, LV_STATE_CHECKED);
  settings->night_override = true;
  settings->night_desired = enabled;
  settings->night_until = lv_tick_get();
  platform().setNightMode(enabled);
}

/** Brightness block: caption, metric value and the slider underneath. */
void make_brightness_block(SettingsScreen& s, lv_obj_t* panel) {
  lv_obj_t* block = make_flex_column(panel, UI_GAP_INLINE);
  lv_obj_set_width(block, LV_PCT(100));
  lv_obj_set_style_pad_bottom(block, UI_BLOCK_BOTTOM_PAD, 0);

  lv_obj_t* header = make_flex_row(block, UI_GAP_INLINE);
  lv_obj_set_width(header, LV_PCT(100));
  lv_obj_set_flex_align(header, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_END,
                        LV_FLEX_ALIGN_START);
  lv_obj_t* caption = make_label(header, "Яркость", nullptr);
  lv_obj_set_style_text_font(caption, UI_FONT_BODY, 0);
  set_text_role(caption, UiColorRole::Text);
  lv_obj_t* unit = nullptr;
  make_value_unit(header, &s.brightness_value, &unit, "80", "%",
                  UiValueScale::Body);
  lv_obj_set_style_text_font(s.brightness_value, UI_FONT_BODY, 0);
  set_text_role(s.brightness_value, UiColorRole::Accent);
  if (unit != nullptr) {
    lv_obj_set_style_text_font(unit, UI_FONT_BODY, 0);
    set_text_role(unit, UiColorRole::Accent);
    /* Both sides are BODY here, so no baseline lift is needed. */
    lv_obj_set_style_pad_bottom(unit, 0, 0);
  }

  s.slider = lv_slider_create(block);
  lv_obj_set_width(s.slider, LV_PCT(100));
  lv_obj_set_height(s.slider, UI_SLIDER_H);
  lv_obj_set_ext_click_area(s.slider, UI_SLIDER_HIT_PAD);
  lv_slider_set_range(s.slider, 0, 100);
  lv_slider_set_value(s.slider, 80, LV_ANIM_OFF);
  lv_obj_add_style(s.slider, &theme().slider_track, LV_PART_MAIN);
  lv_obj_add_style(s.slider, &theme().slider_indicator, LV_PART_INDICATOR);
  lv_obj_add_style(s.slider, &theme().slider_knob, LV_PART_KNOB);
  lv_obj_add_event_cb(s.slider, brightness_changed_cb, LV_EVENT_VALUE_CHANGED,
                      &s);
}

}  // namespace

void settings_create(SettingsScreen& s, lv_event_cb_t version_cb,
                     lv_event_cb_t gesture_cb, lv_event_cb_t menu_cb,
                     lv_event_cb_t schedule_cb,
                     lv_event_cb_t brightness_cb) {
  lv_obj_t* scr = ui_screen();
  if (gesture_cb != nullptr) {
    lv_obj_add_event_cb(scr, gesture_cb, LV_EVENT_GESTURE, nullptr);
  }
  s.screen = scr;

  ui_header_tabs(s.status, scr, menu_cb, version_cb, 0);

  lv_obj_t* content = make_flex_column(scr, UI_GAP);
  lv_obj_set_width(content, LV_PCT(100));
  lv_obj_set_flex_grow(content, 1);

  lv_obj_t* panel = ui_card(content);
  lv_obj_set_width(panel, LV_PCT(100));
  lv_obj_set_flex_grow(panel, 1);
  lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

  make_brightness_block(s, panel);

  ui_toggle_row(panel, "Ночной режим", &s.night_switch, night_changed_cb, &s);
  lv_obj_set_style_opa(s.night_switch, LV_OPA_40, LV_STATE_DISABLED);

  s.schedule_button =
      ui_list_row(panel, "Расписание", nullptr, schedule_cb, &s,
                  &s.schedule_summary);
  s.brightness_modes_button =
      ui_list_row(panel, "Яркость режимов", nullptr, brightness_cb, &s,
                  &s.brightness_modes_summary);

  lv_obj_t* hint = make_label(
      panel, "0% выключает подсветку · настройки сохраняются", nullptr);
  lv_obj_set_style_text_font(hint, UI_FONT_CAPTION, 0);
  set_text_role(hint, UiColorRole::MutedDim);
  lv_obj_set_width(hint, LV_PCT(100));
  lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_DOTS);

  s.footer = make_label(content, "", nullptr);
  lv_obj_set_style_text_font(s.footer, UI_FONT_CAPTION, 0);
  set_text_role(s.footer, UiColorRole::MutedDim);
  lv_obj_set_size(s.footer, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_style_text_align(s.footer, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(s.footer, LV_LABEL_LONG_MODE_WRAP);
}

void settings_update(SettingsScreen& s, const AppState& state) {
  status_bar_update(s.status, state);

  char buffer[96];
  char evening[8];
  char night[8];
  char day[8];
  format_hhmm(state.schedule.evening_min, evening, sizeof(evening));
  format_hhmm(state.schedule.night_min, night, sizeof(night));
  format_hhmm(state.schedule.day_min, day, sizeof(day));
  std::snprintf(buffer, sizeof(buffer), "%s / %s / %s%s", evening, night, day,
                state.schedule.enabled ? "  авто" : "");
  set_label_text_safe(s.schedule_summary, buffer);
  std::snprintf(buffer, sizeof(buffer), "%u%% / %u%% / %u%%",
                static_cast<unsigned>(state.brightness),
                static_cast<unsigned>(state.evening_brightness),
                static_cast<unsigned>(state.night_brightness));
  set_label_text_safe(s.brightness_modes_summary, buffer);

  /* Never pull the slider back while the user is holding it. */
  int desired_brightness = clamp_brightness_percent(state.brightness);

  if (s.brightness_override) {
    if (desired_brightness == s.brightness_desired ||
        lv_tick_elaps(s.brightness_until) > 3000U) {
      s.brightness_override = false;
    }
  }

  if (!s.brightness_override) {
    if (!lv_slider_is_dragged(s.slider) &&
        lv_slider_get_value(s.slider) != desired_brightness) {
      s.syncing_slider = true;
      lv_slider_set_value(s.slider, desired_brightness, LV_ANIM_OFF);
      s.syncing_slider = false;
    }
    if (!lv_slider_is_dragged(s.slider)) {
      std::snprintf(buffer, sizeof(buffer), "%d", desired_brightness);
      set_label_text(s.brightness_value, buffer);
    }
  }

  /* Same protection for the switch; the state round-trip may lag. */
  if (s.night_override) {
    if (state.night_mode == s.night_desired ||
        lv_tick_elaps(s.night_until) > 3000U) {
      s.night_override = false;
    }
  }

  if (state.schedule.enabled) {
    lv_obj_add_state(s.night_switch, LV_STATE_DISABLED);
  } else {
    lv_obj_remove_state(s.night_switch, LV_STATE_DISABLED);
  }

  if (!s.night_override && !state.schedule.enabled &&
      !lv_obj_has_state(s.night_switch, LV_STATE_PRESSED)) {
    const bool checked = lv_obj_has_state(s.night_switch, LV_STATE_CHECKED);
    if (checked != state.night_mode) {
      s.syncing_switch = true;
      if (state.night_mode) {
        lv_obj_add_state(s.night_switch, LV_STATE_CHECKED);
      } else {
        lv_obj_remove_state(s.night_switch, LV_STATE_CHECKED);
      }
      s.syncing_switch = false;
    }
  } else if (state.schedule.enabled) {
    const bool should_check = state.display_mode == DisplayMode::Night;
    const bool checked = lv_obj_has_state(s.night_switch, LV_STATE_CHECKED);
    if (checked != should_check) {
      s.syncing_switch = true;
      if (should_check) {
        lv_obj_add_state(s.night_switch, LV_STATE_CHECKED);
      } else {
        lv_obj_remove_state(s.night_switch, LV_STATE_CHECKED);
      }
      s.syncing_switch = false;
    }
  }

  if (state.ota.downloading) {
    std::snprintf(buffer, sizeof(buffer), "Загрузка обновления: %d%%",
                  static_cast<int>(state.ota.progress));
  } else if (state.ota.available && state.ota.version[0] != '\0') {
    std::snprintf(buffer, sizeof(buffer), "Доступно обновление %s",
                  state.ota.version);
  } else if (state.ota.status[0] != '\0') {
    std::snprintf(buffer, sizeof(buffer), "%s", state.ota.status);
  } else {
    char uptime[48];
    format_uptime(state.uptime_s, uptime, sizeof(uptime));
    std::snprintf(buffer, sizeof(buffer), "Время работы: %s", uptime);
  }
  set_label_text_safe(s.footer, buffer);
}

}  // namespace ui
}  // namespace tablo
