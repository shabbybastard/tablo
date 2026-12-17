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
}

}  // namespace ui
}  // namespace tablo
