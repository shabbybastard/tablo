#pragma once

#include <lvgl.h>

#include "core/schedule.h"

namespace tablo {
namespace ui {

/** Semantic colour roles shared by every screen. */
enum class UiColorRole : uint8_t {
  Bg = 0,
  StatusBg,
  Panel,
  PanelAlt,
  Border,
  Text,
  Muted,
  Title,
  Calendar,
  MutedDim,
  Accent,
  Green,
  Red,
  Amber,
  Orange,
  Blue,
  DarkText,
  GreenTint,
  AmberTint,
  RedTint,
  AccentTint,
  AqiOrange,
  AqiViolet,
  Count,
};

struct Palette {
  lv_color_t bg;
  lv_color_t status_bg;
  lv_color_t panel;
  lv_color_t panel_alt;
  lv_color_t border;
  lv_color_t text;
  lv_color_t muted;
  lv_color_t title;
  lv_color_t calendar;
  lv_color_t muted_dim;
  lv_color_t accent;
  lv_color_t green;
  lv_color_t red;
  lv_color_t amber;
  lv_color_t orange;
  lv_color_t blue;
  lv_color_t dark_text;
  lv_color_t green_tint;
  lv_color_t amber_tint;
  lv_color_t red_tint;
  lv_color_t accent_tint;
  lv_color_t aqi_orange;
  lv_color_t aqi_violet;
};

struct Theme {
  DisplayMode mode = DisplayMode::Day;
  bool night = false;
  Palette palette{};

  lv_style_t screen;
  lv_style_t status;
  lv_style_t card;
  lv_style_t divider;

  lv_style_t clock;
  lv_style_t input;
  lv_style_t roller_main;
  lv_style_t roller_selected;

  lv_style_t pill;
  lv_style_t dot_active;
  lv_style_t dot_inactive;
  lv_style_t modal;

  lv_style_t button_primary;
  lv_style_t button_primary_pressed;
  lv_style_t button_ghost;
  lv_style_t button_ghost_pressed;

  lv_style_t slider_track;
  lv_style_t slider_indicator;
  lv_style_t slider_knob;

  lv_style_t switch_track;
  lv_style_t switch_indicator_off;
  lv_style_t switch_indicator_on;
  lv_style_t switch_knob;

  lv_style_t chart;

  lv_style_t text_role[static_cast<size_t>(UiColorRole::Count)];
  lv_style_t bg_role[static_cast<size_t>(UiColorRole::Count)];
  lv_style_t border_role[static_cast<size_t>(UiColorRole::Count)];
};

/** Initialize style objects once, before any screen is built. */
void theme_init();

/** Swap the palette. Safe to call while the UI is running. */
void theme_apply(DisplayMode mode);

Theme& theme();
const Palette& palette();

lv_color_t role_color(UiColorRole role);
/** Tint background paired with a semantic status colour. */
UiColorRole tint_role(UiColorRole role);

/** Attach a shared role style (always applied, used at widget creation). */
void set_text_role(lv_obj_t* obj, UiColorRole role,
                   lv_style_selector_t selector = 0);
void set_bg_role(lv_obj_t* obj, UiColorRole role,
                 lv_style_selector_t selector = 0);
void set_border_role(lv_obj_t* obj, UiColorRole role,
                     lv_style_selector_t selector = 0);

/** Update a role style only when its resolved colour actually changed. */
void set_text_role_if_changed(lv_obj_t* obj, UiColorRole role,
                              lv_style_selector_t selector = 0);
void set_bg_role_if_changed(lv_obj_t* obj, UiColorRole role,
                            lv_style_selector_t selector = 0);

}  // namespace ui
}  // namespace tablo
