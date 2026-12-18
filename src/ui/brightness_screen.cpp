#include "brightness_screen.h"

#include <cstddef>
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

constexpr uint16_t kPwmPresets[] = {150,  600,  1000, 2000,
                                    5000, 10000, 15000, 20000};
constexpr int kPwmCount = static_cast<int>(
    sizeof(kPwmPresets) / sizeof(kPwmPresets[0]));
constexpr uint8_t kMinDutyPresets[] = {1, 5, 10, 14, 20, 25, 30, 40, 50};
constexpr int kMinDutyCount = static_cast<int>(
    sizeof(kMinDutyPresets) / sizeof(kMinDutyPresets[0]));

enum class BrightnessChoiceKind : uint8_t {
  PwmFrequency = 0,
  MinDuty = 1,
};

struct BrightnessChoiceModal {
  BrightnessScreen* screen = nullptr;
  lv_obj_t* overlay = nullptr;
  lv_obj_t* roller = nullptr;
  BrightnessChoiceKind kind = BrightnessChoiceKind::PwmFrequency;
  uint16_t current_hz = 1000;
  uint8_t current_duty = 14;
  int custom_index = -1;
};

void format_pwm_hz(uint16_t hz, char* out, size_t cap) {
  if (out == nullptr || cap == 0) return;
  if (hz >= 1000 && hz % 1000 == 0) {
    std::snprintf(out, cap, "%u кГц",
                  static_cast<unsigned>(hz / 1000));
  } else {
    std::snprintf(out, cap, "%u Гц", static_cast<unsigned>(hz));
  }
}

void set_pwm_label(lv_obj_t* label, uint16_t hz) {
  char text[24];
  format_pwm_hz(hz, text, sizeof(text));
  set_label_text(label, text);
}

void set_min_duty_label(lv_obj_t* label, uint8_t duty) {
  char text[16];
  std::snprintf(text, sizeof(text), "%u%%", static_cast<unsigned>(duty));
  set_label_text(label, text);
}

void close_choice(BrightnessChoiceModal* modal) {
  if (modal == nullptr) return;
  if (modal->screen != nullptr &&
      modal->screen->choice_modal == modal) {
    modal->screen->choice_modal = nullptr;
  }
  if (modal->overlay != nullptr) lv_obj_delete(modal->overlay);
  delete modal;
}

void choice_cancel_cb(lv_event_t* event) {
  close_choice(static_cast<BrightnessChoiceModal*>(
      lv_event_get_user_data(event)));
}

void save_choice(BrightnessChoiceModal* modal) {
  if (modal == nullptr || modal->roller == nullptr ||
      modal->screen == nullptr) {
    return;
  }
  const int index = lv_roller_get_selected(modal->roller);
  uint16_t hz = modal->screen->backlight_pwm_hz;
  uint8_t duty = modal->screen->backlight_min_duty;
  if (modal->kind == BrightnessChoiceKind::PwmFrequency) {
    if (modal->custom_index >= 0 && index == modal->custom_index) {
      hz = modal->current_hz;
    } else if (index >= 0 && index < kPwmCount) {
      hz = kPwmPresets[index];
    }
  } else {
    if (modal->custom_index >= 0 && index == modal->custom_index) {
      duty = modal->current_duty;
    } else if (index >= 0 && index < kMinDutyCount) {
      duty = kMinDutyPresets[index];
    }
  }
  close_choice(modal);
  platform().setBacklightConfig(hz, duty);
}

void choice_save_cb(lv_event_t* event) {
  save_choice(static_cast<BrightnessChoiceModal*>(
      lv_event_get_user_data(event)));
}

void open_choice(BrightnessScreen& screen, BrightnessChoiceKind kind) {
  if (screen.choice_modal != nullptr) return;
  auto* modal = new BrightnessChoiceModal();
  modal->screen = &screen;
  modal->kind = kind;
  modal->current_hz = screen.backlight_pwm_hz;
  modal->current_duty = screen.backlight_min_duty;
  screen.choice_modal = modal;

  UiModal base = ui_modal_open(false, false);
  modal->overlay = base.overlay;
  lv_obj_t* panel = base.panel;
  ui_modal_title(panel,
                 kind == BrightnessChoiceKind::PwmFrequency
                     ? "ШИМ подсветки"
                     : "Мин. скважность");
  lv_obj_t* hint = make_caption(
      panel, kind == BrightnessChoiceKind::PwmFrequency
                 ? "1 кГц — совместимо; 15–20 кГц — тише"
                 : "Ниже порога подсветка гаснет");
  lv_obj_set_width(hint, LV_PCT(100));
  lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);

  char options[512] = {};
  size_t used = 0;
  int selected = 0;
  auto append_option = [&](const char* text) {
    const int written = std::snprintf(
        options + used, sizeof(options) - used, used == 0 ? "%s" : "\n%s",
        text);
    if (written < 0 || static_cast<size_t>(written) >= sizeof(options) - used) {
      options[used] = '\0';
      return;
    }
    used += static_cast<size_t>(written);
  };
  if (kind == BrightnessChoiceKind::PwmFrequency) {
    selected = kPwmCount;
    for (int i = 0; i < kPwmCount; ++i) {
      char text[24];
      format_pwm_hz(kPwmPresets[i], text, sizeof(text));
      append_option(text);
      if (kPwmPresets[i] == modal->current_hz) selected = i;
    }
    if (selected == kPwmCount) {
      char text[24];
      format_pwm_hz(modal->current_hz, text, sizeof(text));
      append_option(text);
      modal->custom_index = kPwmCount;
    }
  } else {
    selected = kMinDutyCount;
    for (int i = 0; i < kMinDutyCount; ++i) {
      char text[16];
      std::snprintf(text, sizeof(text), "%u%%",
                    static_cast<unsigned>(kMinDutyPresets[i]));
      append_option(text);
      if (kMinDutyPresets[i] == modal->current_duty) selected = i;
    }
    if (selected == kMinDutyCount) {
      char text[16];
      std::snprintf(text, sizeof(text), "%u%%",
                    static_cast<unsigned>(modal->current_duty));
      append_option(text);
      modal->custom_index = kMinDutyCount;
    }
  }
  modal->roller = ui_roller(panel, options, static_cast<uint16_t>(selected), 3);

  lv_obj_t* buttons = ui_btn_row(panel);
  ui_button(buttons, "Отмена", false, choice_cancel_cb, modal);
  ui_button(buttons, "Готово", true, choice_save_cb, modal);
}

void pwm_clicked_cb(lv_event_t* event) {
  auto* screen =
      static_cast<BrightnessScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) {
    open_choice(*screen, BrightnessChoiceKind::PwmFrequency);
  }
}

void min_duty_clicked_cb(lv_event_t* event) {
  auto* screen =
      static_cast<BrightnessScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) {
    open_choice(*screen, BrightnessChoiceKind::MinDuty);
  }
}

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

/** Only the number goes into the value label; "%" is its own caption. */
void set_value_text(BrightnessControl& control, uint8_t percent) {
  char buffer[8];
  std::snprintf(buffer, sizeof(buffer), "%u",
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

/* ----------------------------------------------------------- flex helpers */

/** One mode block: name, metric value with "%" and the slider under it. */
void add_mode_row(lv_obj_t* card, BrightnessMode mode, BrightnessScreen& screen) {
  BrightnessControl& control = screen.controls[mode_index(mode)];
  const uint8_t initial = mode == BrightnessMode::Day
                              ? 80
                              : (mode == BrightnessMode::Evening ? 48 : 20);
  control.desired = initial;

  lv_obj_t* block = make_flex_column(card, UI_GAP);
  lv_obj_set_width(block, LV_PCT(100));
  lv_obj_set_style_pad_bottom(block, UI_BLOCK_BOTTOM_PAD, 0);

  lv_obj_t* header = make_flex_row(block, UI_GAP);
  lv_obj_set_flex_align(header, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_START);

  lv_obj_t* name = make_label(header, mode_title(mode), nullptr);
  lv_obj_set_style_text_font(name, UI_FONT_BODY, 0);
  set_text_role(name, UiColorRole::Text);
  lv_obj_set_size(name, LV_SIZE_CONTENT, LV_SIZE_CONTENT);

  char initial_text[8];
  std::snprintf(initial_text, sizeof(initial_text), "%u",
                static_cast<unsigned>(initial));
  make_value_unit(header, &control.value, nullptr, initial_text, "%",
                  UiValueScale::Body);

  control.slider = lv_slider_create(block);
  lv_obj_set_size(control.slider, LV_PCT(100), UI_SLIDER_H);
  lv_obj_set_ext_click_area(control.slider, UI_SLIDER_HIT_PAD);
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
  lv_obj_t* scr = ui_screen();
  s.screen = scr;

  ui_header_sub(scr, "Яркость режимов", back_cb, &s.back_button);

  /* Single card, three equally spaced control blocks. */
  lv_obj_t* panel = ui_card(scr);
  lv_obj_set_width(panel, LV_PCT(100));
  lv_obj_set_flex_grow(panel, 1);
  lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

  for (size_t i = 0; i < mode_index(BrightnessMode::Count); ++i) {
    add_mode_row(panel, static_cast<BrightnessMode>(i), s);
  }

  ui_list_row(panel, "ШИМ подсветки", nullptr, pwm_clicked_cb, &s,
              &s.pwm_value);
  ui_list_row(panel, "Мин. скважность", nullptr, min_duty_clicked_cb, &s,
              &s.min_duty_value);
  set_pwm_label(s.pwm_value, s.backlight_pwm_hz);
  set_min_duty_label(s.min_duty_value, s.backlight_min_duty);

  lv_obj_t* hint = make_caption(
      scr,
      "0% - выключить, 1-100% - яркость. Коснитесь экрана или откройте веб.");
  lv_obj_set_width(hint, LV_PCT(100));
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
  s.backlight_pwm_hz = state.backlight_pwm_hz;
  s.backlight_min_duty = state.backlight_min_duty;
  set_pwm_label(s.pwm_value, s.backlight_pwm_hz);
  set_min_duty_label(s.min_duty_value, s.backlight_min_duty);
}

void brightness_close_modal(BrightnessScreen& s) {
  close_choice(static_cast<BrightnessChoiceModal*>(s.choice_modal));
}

#ifdef TABLO_UI_TEST
void brightness_open_choice_for_test(BrightnessScreen& screen, int kind) {
  open_choice(screen, kind == 1 ? BrightnessChoiceKind::MinDuty
                                : BrightnessChoiceKind::PwmFrequency);
}

bool brightness_choice_visible_for_test(const BrightnessScreen& screen) {
  return screen.choice_modal != nullptr;
}

void brightness_choice_select_for_test(BrightnessScreen& screen, int index) {
  auto* modal =
      static_cast<BrightnessChoiceModal*>(screen.choice_modal);
  if (modal == nullptr || modal->roller == nullptr) return;
  if (index < 0) index = 0;
  lv_roller_set_selected(modal->roller, static_cast<uint32_t>(index),
                         LV_ANIM_OFF);
}

void brightness_choice_save_for_test(BrightnessScreen& screen) {
  save_choice(static_cast<BrightnessChoiceModal*>(screen.choice_modal));
}

void brightness_choice_cancel_for_test(BrightnessScreen& screen) {
  close_choice(static_cast<BrightnessChoiceModal*>(screen.choice_modal));
}
#endif

}  // namespace ui
}  // namespace tablo
