#include "options_screen.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/date_format.h"
#include "core/platform.h"
#include "core/settings.h"
#include "core/state_store.h"
#include "theme.h"
#include "ui_theme.h"
#include "widgets.h"

namespace tablo {
namespace ui {
namespace {

constexpr int kTzMin = -12;
constexpr int kTzMax = 14;
constexpr int kTzCount = kTzMax - kTzMin + 1;

const uint16_t kRotationIntervals[] = {10, 15, 30, 60, 120, 300};
constexpr int kRotationCount =
    static_cast<int>(sizeof(kRotationIntervals) / sizeof(kRotationIntervals[0]));

int rotation_index(uint16_t seconds) {
  for (int i = 0; i < kRotationCount; ++i) {
    if (kRotationIntervals[i] == seconds) return i;
  }
  return 2;  // 30 s
}

const char* utc_label(int hours) {
  static char labels[kTzCount][10];
  static bool ready = false;
  if (!ready) {
    for (int h = kTzMin; h <= kTzMax; ++h) {
      if (h == 0) {
        std::snprintf(labels[h - kTzMin], sizeof(labels[0]), "UTC");
      } else {
        std::snprintf(labels[h - kTzMin], sizeof(labels[0]), "UTC%+d", h);
      }
    }
    ready = true;
  }
  const int index = hours < kTzMin ? 0 : (hours > kTzMax ? kTzCount - 1
                                                          : hours - kTzMin);
  return labels[index];
}

bool parse_utc_offset(const char* timezone, int& hours) {
  if (timezone == nullptr || timezone[0] == '\0') return false;
  const char* plus = std::strrchr(timezone, '+');
  const char* minus = std::strrchr(timezone, '-');
  const char* sign = plus;
  if (minus != nullptr && (sign == nullptr || minus > sign)) sign = minus;
  if (sign == nullptr) {
    // "UTC0" and similar names without an explicit offset.
    const char* digits = timezone;
    while (*digits != '\0' && (*digits < '0' || *digits > '9')) ++digits;
    if (*digits == '\0') return false;
    // POSIX names without an explicit sign are west of UTC: EST5 = UTC-5.
    hours = -std::atoi(digits);
  } else {
    const int value = std::atoi(sign + 1);
    hours = *sign == '-' ? value : -value;
  }
  if (hours < kTzMin) hours = kTzMin;
  if (hours > kTzMax) hours = kTzMax;
  return true;
}

void make_posix_tz(int hours, char* out, size_t cap) {
  if (hours == 0) {
    std::snprintf(out, cap, "UTC0");
  } else if (hours > 0) {
    std::snprintf(out, cap, "UTC-%d", hours);
  } else {
    std::snprintf(out, cap, "UTC+%d", -hours);
  }
}

enum class ChoiceKind {
  Timezone,
  DateFormat,
};

struct ChoiceModal {
  OptionsScreen* screen = nullptr;
  lv_obj_t* overlay = nullptr;
  lv_obj_t* roller = nullptr;
  ChoiceKind kind = ChoiceKind::Timezone;
};


void close_choice(ChoiceModal* modal) {
  if (modal == nullptr) return;
  if (modal->screen != nullptr) modal->screen->choice = nullptr;
  if (modal->overlay != nullptr) lv_obj_delete(modal->overlay);
  delete modal;
}

void choice_cancel_cb(lv_event_t* event) {
  close_choice(static_cast<ChoiceModal*>(lv_event_get_user_data(event)));
}

void save_choice(ChoiceModal* modal) {
  if (modal == nullptr || modal->roller == nullptr) return;
  const int index = lv_roller_get_selected(modal->roller);
  switch (modal->kind) {
    case ChoiceKind::Timezone: {
      char timezone[16] = {};
      make_posix_tz(index + kTzMin, timezone, sizeof(timezone));
      platform().setTimezone(timezone);
      break;
    }
    case ChoiceKind::DateFormat:
      platform().setDateFormat(static_cast<DateFormat>(index));
      break;
  }
  close_choice(modal);
}

void choice_save_cb(lv_event_t* event) {
  save_choice(static_cast<ChoiceModal*>(lv_event_get_user_data(event)));
}

void open_choice(OptionsScreen& screen, ChoiceKind kind) {
  if (screen.choice != nullptr) return;
  auto* modal = new ChoiceModal();
  modal->screen = &screen;
  modal->kind = kind;
  screen.choice = modal;

  UiModal base = ui_modal_open(false, false);
  modal->overlay = base.overlay;
  lv_obj_t* panel = base.panel;
  const char* title_text = "Часовой пояс";
  if (kind == ChoiceKind::DateFormat) title_text = "Формат даты";
  ui_modal_title(panel, title_text);

  char options[512] = {};
  size_t used = 0;
  if (kind == ChoiceKind::Timezone) {
    for (int h = kTzMin; h <= kTzMax; ++h) {
      const int written = std::snprintf(options + used, sizeof(options) - used,
                                        h == kTzMin ? "%s" : "\n%s", utc_label(h));
      if (written < 0 || static_cast<size_t>(written) >= sizeof(options) - used) {
        options[used] = '\0';
        break;
      }
      used += static_cast<size_t>(written);
    }
  } else if (kind == ChoiceKind::DateFormat) {
    for (int i = 0; i < 3; ++i) {
      const int written = std::snprintf(
          options + used, sizeof(options) - used, i == 0 ? "%s" : "\n%s",
          date_format_label(static_cast<DateFormat>(i)));
      if (written < 0 || static_cast<size_t>(written) >= sizeof(options) - used) {
        options[used] = '\0';
        break;
      }
      used += static_cast<size_t>(written);
    }
  }

  int selected = screen.timezone_hours - kTzMin;
  if (kind == ChoiceKind::DateFormat) {
    selected = static_cast<int>(screen.date_format);
  }
  if (selected < 0) selected = 0;
  modal->roller = ui_roller(panel, options, static_cast<uint16_t>(selected), 3);

  lv_obj_t* buttons = ui_btn_row(panel);
  ui_button(buttons, "Отмена", false, choice_cancel_cb, modal);
  ui_button(buttons, "Готово", true, choice_save_cb, modal);
}

struct RotationModal {
  OptionsScreen* screen = nullptr;
  lv_obj_t* overlay = nullptr;
  lv_obj_t* enable_switch = nullptr;
  lv_obj_t* roller = nullptr;
  uint16_t current_s = 0;
  int custom_index = -1;
};

void close_rotation(RotationModal* modal) {
  if (modal == nullptr) return;
  if (modal->screen != nullptr) modal->screen->rotation_modal = nullptr;
  if (modal->overlay != nullptr) lv_obj_delete(modal->overlay);
  delete modal;
}

void rotation_cancel_cb(lv_event_t* event) {
  close_rotation(static_cast<RotationModal*>(lv_event_get_user_data(event)));
}

void save_rotation(RotationModal* modal) {
  if (modal == nullptr || modal->enable_switch == nullptr ||
      modal->roller == nullptr) {
    return;
  }
  const bool enabled =
      lv_obj_has_state(modal->enable_switch, LV_STATE_CHECKED);
  const int index = lv_roller_get_selected(modal->roller);
  uint16_t interval =
      kRotationIntervals[index >= 0 && index < kRotationCount ? index : 2];
  if (modal->custom_index >= 0 && index == modal->custom_index) {
    interval = modal->current_s;
  }
  close_rotation(modal);
  platform().setRotation(enabled, interval);
}

void rotation_save_cb(lv_event_t* event) {
  save_rotation(static_cast<RotationModal*>(lv_event_get_user_data(event)));
}

void rotation_cb(lv_event_t* event) {
  auto* screen = static_cast<OptionsScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) options_open_rotation(*screen);
}

void timezone_cb(lv_event_t* event) {
  auto* screen = static_cast<OptionsScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) open_choice(*screen, ChoiceKind::Timezone);
}

void date_format_cb(lv_event_t* event) {
  auto* screen = static_cast<OptionsScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) open_choice(*screen, ChoiceKind::DateFormat);
}


void note_cb(lv_event_t* event) {
  auto* screen = static_cast<OptionsScreen*>(lv_event_get_user_data(event));
  if (screen == nullptr || screen->note_switch == nullptr) return;
  platform().setNoteEnabled(
      lv_obj_has_state(screen->note_switch, LV_STATE_CHECKED));
}

void weather_cb(lv_event_t* event) {
  auto* screen = static_cast<OptionsScreen*>(lv_event_get_user_data(event));
  if (screen == nullptr || screen->weather_switch == nullptr) return;
  platform().setWeatherEnabled(
      lv_obj_has_state(screen->weather_switch, LV_STATE_CHECKED));
}

}  // namespace

void options_create(OptionsScreen& s, lv_event_cb_t version_cb,
                    lv_event_cb_t menu_cb, lv_event_cb_t wifi_cb) {
  lv_obj_t* scr = ui_screen();
  s.screen = scr;

  ui_header_tabs(s.status, scr, menu_cb, version_cb, 1);

  lv_obj_t* content = make_flex_column(scr, UI_GAP);
  lv_obj_set_width(content, LV_PCT(100));
  lv_obj_set_flex_grow(content, 1);

  lv_obj_t* panel = ui_card(content);
  lv_obj_set_width(panel, LV_PCT(100));
  lv_obj_set_flex_grow(panel, 1);
  lv_obj_set_style_pad_row(panel, UI_GAP_INLINE, 0);

  ui_list_row(panel, "Часовой пояс", nullptr, timezone_cb, &s,
              &s.timezone_value);
  ui_toggle_row(panel, "Погода", &s.weather_switch, weather_cb, &s);
  ui_list_row(panel, "Формат даты", nullptr, date_format_cb, &s,
              &s.date_format_value);
  ui_list_row(panel, "Ротация экранов", nullptr, rotation_cb, &s,
              &s.rotation_value);
  ui_toggle_row(panel, "Заметка", &s.note_switch, note_cb, &s);
  ui_list_row(panel, "Wi-Fi", nullptr, wifi_cb, &s, &s.wifi_value);

}

void options_update(OptionsScreen& s, const AppState& state) {
  status_bar_update(s.status, state);

  int hours = 3;
  if (!parse_utc_offset(state.timezone, hours)) hours = 3;
  s.timezone_hours = hours;
  set_label_text(s.timezone_value, utc_label(hours));

  s.date_format = state.date_format;
  set_label_text_safe(s.date_format_value,
                      date_format_label(state.date_format));

  if (state.weather_enabled != s.last_weather_enabled) {
    s.last_weather_enabled = state.weather_enabled;
    if (state.weather_enabled) {
      lv_obj_add_state(s.weather_switch, LV_STATE_CHECKED);
    } else {
      lv_obj_remove_state(s.weather_switch, LV_STATE_CHECKED);
    }
  }

  if (state.rotation_enabled) {
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%u с",
                  static_cast<unsigned>(state.rotation_interval_s));
    set_label_text(s.rotation_value, buffer);
  } else {
    set_label_text(s.rotation_value, "выкл");
  }

  if (state.note_enabled != s.last_note_enabled) {
    s.last_note_enabled = state.note_enabled;
    if (state.note_enabled) {
      lv_obj_add_state(s.note_switch, LV_STATE_CHECKED);
    } else {
      lv_obj_remove_state(s.note_switch, LV_STATE_CHECKED);
    }
  }

  set_label_text_safe(s.wifi_value,
                      state.wifi_ssid[0] != '\0' ? state.wifi_ssid
                                                  : "Не задана");
}

void options_open_rotation(OptionsScreen& s) {
  if (s.rotation_modal != nullptr) return;

  auto* modal = new RotationModal();
  modal->screen = &s;
  s.rotation_modal = modal;

  UiModal base = ui_modal_open(false, false);
  modal->overlay = base.overlay;
  lv_obj_t* panel = base.panel;
  ui_modal_title(panel, "Ротация экранов");

  const AppState state = g_state.snapshot();
  ui_toggle_row(panel, "Автопереключение", &modal->enable_switch, nullptr,
                nullptr);
  if (state.rotation_enabled) {
    lv_obj_add_state(modal->enable_switch, LV_STATE_CHECKED);
  }

  make_caption(panel, "Интервал");

  char options[160] = {};
  size_t used = 0;
  for (int i = 0; i < kRotationCount; ++i) {
    const int written = std::snprintf(
        options + used, sizeof(options) - used, i == 0 ? "%u с" : "\n%u с",
        static_cast<unsigned>(kRotationIntervals[i]));
    if (written < 0 || static_cast<size_t>(written) >= sizeof(options) - used) {
      options[used] = '\0';
      break;
    }
    used += static_cast<size_t>(written);
  }
  modal->current_s = state.rotation_interval_s;
  modal->custom_index = -1;
  bool is_preset = false;
  for (int i = 0; i < kRotationCount; ++i) {
    if (kRotationIntervals[i] == modal->current_s) {
      is_preset = true;
      break;
    }
  }
  if (!is_preset) {
    const int written = std::snprintf(
        options + used, sizeof(options) - used, "\n%u с (сейчас)",
        static_cast<unsigned>(modal->current_s));
    if (written > 0 && static_cast<size_t>(written) < sizeof(options) - used) {
      modal->custom_index = kRotationCount;
    }
  }

  modal->roller = ui_roller(
      panel, options,
      static_cast<uint16_t>(modal->custom_index >= 0
                                ? modal->custom_index
                                : rotation_index(state.rotation_interval_s)),
      3);

  lv_obj_t* buttons = ui_btn_row(panel);
  ui_button(buttons, "Отмена", false, rotation_cancel_cb, modal);
  ui_button(buttons, "Готово", true, rotation_save_cb, modal);
}

bool options_rotation_modal_visible(const OptionsScreen& s) {
  return s.rotation_modal != nullptr;
}

void options_rotation_set_enabled(OptionsScreen& s, bool enabled) {
  auto* modal = static_cast<RotationModal*>(s.rotation_modal);
  if (modal == nullptr || modal->enable_switch == nullptr) return;
  if (enabled) {
    lv_obj_add_state(modal->enable_switch, LV_STATE_CHECKED);
  } else {
    lv_obj_remove_state(modal->enable_switch, LV_STATE_CHECKED);
  }
}

void options_rotation_select(OptionsScreen& s, int index) {
  auto* modal = static_cast<RotationModal*>(s.rotation_modal);
  if (modal == nullptr || modal->roller == nullptr) return;
  const int total = kRotationCount + (modal->custom_index >= 0 ? 1 : 0);
  if (index < 0) index = 0;
  if (index >= total) index = total - 1;
  lv_roller_set_selected(modal->roller, static_cast<uint16_t>(index),
                         LV_ANIM_OFF);
}

void options_rotation_save(OptionsScreen& s) {
  save_rotation(static_cast<RotationModal*>(s.rotation_modal));
}

void options_rotation_cancel(OptionsScreen& s) {
  close_rotation(static_cast<RotationModal*>(s.rotation_modal));
}

void options_close_modals(OptionsScreen& s) {
  close_choice(static_cast<ChoiceModal*>(s.choice));
  close_rotation(static_cast<RotationModal*>(s.rotation_modal));
}

#ifdef TABLO_UI_TEST
void options_open_timezone_for_test(OptionsScreen& s) {
  open_choice(s, ChoiceKind::Timezone);
}

void options_open_date_format_for_test(OptionsScreen& s) {
  open_choice(s, ChoiceKind::DateFormat);
}

bool options_choice_visible_for_test(const OptionsScreen& s) {
  return s.choice != nullptr;
}

void options_choice_select_for_test(OptionsScreen& s, int index) {
  auto* modal = static_cast<ChoiceModal*>(s.choice);
  if (modal != nullptr && modal->roller != nullptr && index >= 0) {
    lv_roller_set_selected(modal->roller, static_cast<uint16_t>(index),
                           LV_ANIM_OFF);
  }
}

void options_save_choice_for_test(OptionsScreen& s) {
  save_choice(static_cast<ChoiceModal*>(s.choice));
}

void options_cancel_choice_for_test(OptionsScreen& s) {
  close_choice(static_cast<ChoiceModal*>(s.choice));
}
#endif

}  // namespace ui
}  // namespace tablo
