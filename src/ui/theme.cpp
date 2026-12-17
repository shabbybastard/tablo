#include "theme.h"

#include "fonts/fonts.h"
#include "ui_theme.h"

namespace tablo {
namespace ui {
namespace {

Theme g_theme;

constexpr size_t kRoleCount = static_cast<size_t>(UiColorRole::Count);

Palette make_palette(DisplayMode mode) {
  Palette p{};
  if (mode == DisplayMode::Night) {
    p.bg = ui_color(UI_COLOR_NIGHT_BG);
    p.status_bg = ui_color(UI_COLOR_NIGHT_BG);
    p.panel = ui_color(UI_COLOR_NIGHT_PANEL);
    p.panel_alt = ui_color(UI_COLOR_NIGHT_PANEL_ALT);
    p.border = ui_color(UI_COLOR_NIGHT_BORDER);
    p.text = ui_color(UI_COLOR_NIGHT_TEXT);
    p.muted = ui_color(UI_COLOR_NIGHT_MUTED);
    p.title = ui_color(UI_COLOR_NIGHT_TITLE);
    p.calendar = ui_color(UI_COLOR_NIGHT_CALENDAR);
    p.muted_dim = ui_color(UI_COLOR_NIGHT_MUTED_DIM);
    p.accent = ui_color(UI_COLOR_NIGHT_ACCENT);
    p.green = ui_color(UI_COLOR_NIGHT_OK);
    p.red = ui_color(UI_COLOR_NIGHT_ERROR);
    p.amber = ui_color(UI_COLOR_NIGHT_WARNING);
    p.orange = ui_color(UI_COLOR_NIGHT_WARNING);
    p.blue = ui_color(UI_COLOR_NIGHT_BLUE);
    p.dark_text = ui_color(UI_COLOR_NIGHT_BG);
    p.green_tint = ui_color(UI_COLOR_NIGHT_OK_TINT);
    p.amber_tint = ui_color(UI_COLOR_NIGHT_WARNING_TINT);
    p.red_tint = ui_color(UI_COLOR_NIGHT_ERROR_TINT);
    p.accent_tint = ui_color(UI_COLOR_NIGHT_ACCENT_TINT);
    p.aqi_orange = ui_color(UI_COLOR_NIGHT_AQI_ORANGE);
    p.aqi_violet = ui_color(UI_COLOR_NIGHT_AQI_VIOLET);
  } else if (mode == DisplayMode::Evening) {
    p.bg = ui_color(UI_COLOR_EVENING_BG);
    p.status_bg = ui_color(UI_COLOR_EVENING_BG);
    p.panel = ui_color(UI_COLOR_EVENING_PANEL);
    p.panel_alt = ui_color(UI_COLOR_EVENING_PANEL_ALT);
    p.border = ui_color(UI_COLOR_EVENING_BORDER);
    p.text = ui_color(UI_COLOR_EVENING_TEXT);
    p.muted = ui_color(UI_COLOR_EVENING_MUTED);
    p.title = ui_color(UI_COLOR_EVENING_TITLE);
    p.calendar = ui_color(UI_COLOR_EVENING_CALENDAR);
    p.muted_dim = ui_color(UI_COLOR_EVENING_MUTED_DIM);
    p.accent = ui_color(UI_COLOR_EVENING_ACCENT);
    p.green = ui_color(UI_COLOR_EVENING_OK);
    p.red = ui_color(UI_COLOR_EVENING_ERROR);
    p.amber = ui_color(UI_COLOR_EVENING_WARNING);
    p.orange = ui_color(UI_COLOR_EVENING_WARNING);
    p.blue = ui_color(UI_COLOR_EVENING_BLUE);
    p.dark_text = ui_color(UI_COLOR_EVENING_BG);
    p.green_tint = ui_color(UI_COLOR_EVENING_OK_TINT);
    p.amber_tint = ui_color(UI_COLOR_EVENING_WARNING_TINT);
    p.red_tint = ui_color(UI_COLOR_EVENING_ERROR_TINT);
    p.accent_tint = ui_color(UI_COLOR_EVENING_ACCENT_TINT);
    p.aqi_orange = ui_color(UI_COLOR_EVENING_AQI_ORANGE);
    p.aqi_violet = ui_color(UI_COLOR_EVENING_AQI_VIOLET);
  } else {
    p.bg = ui_color(UI_COLOR_BG_CANVAS);
    p.status_bg = ui_color(UI_COLOR_BG_CANVAS);
    p.panel = ui_color(UI_COLOR_BG_CARD);
    p.panel_alt = ui_color(UI_COLOR_BG_ELEVATED);
    p.border = ui_color(UI_COLOR_BORDER);
    p.text = ui_color(UI_COLOR_TEXT_PRIMARY);
    p.muted = ui_color(UI_COLOR_TEXT_SECONDARY);
    p.title = ui_color(UI_COLOR_TEXT_TITLE);
    p.calendar = ui_color(UI_COLOR_TEXT_CALENDAR);
    p.muted_dim = ui_color(UI_COLOR_TEXT_MUTED);
    p.accent = ui_color(UI_COLOR_ACCENT);
    p.green = ui_color(UI_COLOR_OK);
    p.red = ui_color(UI_COLOR_ERROR);
    p.amber = ui_color(UI_COLOR_WARNING);
    /* UI_STYLEGUIDE has a 3-level status palette; orange tracks amber. */
    p.orange = ui_color(UI_COLOR_WARNING);
    p.blue = ui_color(UI_COLOR_ACCENT);
    p.dark_text = ui_color(UI_COLOR_BG_CANVAS);
    p.green_tint = ui_color(UI_COLOR_OK_TINT);
    p.amber_tint = ui_color(UI_COLOR_WARNING_TINT);
    p.red_tint = ui_color(UI_COLOR_ERROR_TINT);
    p.accent_tint = ui_color(UI_COLOR_ACCENT_TINT);
    p.aqi_orange = ui_color(UI_COLOR_AQI_ORANGE);
    p.aqi_violet = ui_color(UI_COLOR_AQI_VIOLET);
  }
  return p;
}

void init_component_styles() {
  Theme& t = g_theme;
  lv_style_init(&t.screen);
  lv_style_init(&t.status);
  lv_style_init(&t.card);
  lv_style_init(&t.divider);
  lv_style_init(&t.clock);
  lv_style_init(&t.input);
  lv_style_init(&t.roller_main);
  lv_style_init(&t.roller_selected);
  lv_style_init(&t.pill);
  lv_style_init(&t.dot_active);
  lv_style_init(&t.dot_inactive);
  lv_style_init(&t.modal);
  lv_style_init(&t.button_primary);
  lv_style_init(&t.button_primary_pressed);
  lv_style_init(&t.button_ghost);
  lv_style_init(&t.button_ghost_pressed);
  lv_style_init(&t.slider_track);
  lv_style_init(&t.slider_indicator);
  lv_style_init(&t.slider_knob);
  lv_style_init(&t.switch_track);
  lv_style_init(&t.switch_indicator_off);
  lv_style_init(&t.switch_indicator_on);
  lv_style_init(&t.switch_knob);
  lv_style_init(&t.chart);
  for (size_t i = 0; i < kRoleCount; ++i) {
    lv_style_init(&t.text_role[i]);
    lv_style_init(&t.bg_role[i]);
    lv_style_init(&t.border_role[i]);
  }

  /* Fonts never change at runtime. */
  lv_style_set_text_font(&t.clock, UI_FONT_CLOCK);
  lv_style_set_text_font(&t.input, UI_FONT_BODY);
  lv_style_set_text_font(&t.roller_main, UI_FONT_METRIC);
  lv_style_set_text_font(&t.roller_selected, UI_FONT_METRIC);

  /* Geometry. */
  lv_style_set_radius(&t.screen, 0);
  lv_style_set_border_width(&t.screen, 0);
  lv_style_set_pad_all(&t.screen, 0);

  lv_style_set_radius(&t.status, 0);
  lv_style_set_border_width(&t.status, 0);
  lv_style_set_pad_all(&t.status, 0);

  lv_style_set_radius(&t.card, UI_RADIUS_CARD);
  lv_style_set_border_width(&t.card, UI_BORDER_W);
  lv_style_set_border_opa(&t.card, UI_OPA_BORDER);
  lv_style_set_pad_all(&t.card, UI_CARD_PAD);
  lv_style_set_shadow_width(&t.card, 0);

  lv_style_set_radius(&t.divider, 0);

  lv_style_set_radius(&t.input, UI_RADIUS_INNER);
  lv_style_set_border_width(&t.input, UI_BORDER_W);
  lv_style_set_border_opa(&t.input, UI_OPA_BORDER);
  lv_style_set_bg_opa(&t.input, LV_OPA_COVER);
  lv_style_set_pad_hor(&t.input, UI_INPUT_PAD_H);
  lv_style_set_pad_ver(&t.input, UI_INPUT_PAD_V);
  lv_style_set_shadow_width(&t.input, 0);

  lv_style_set_bg_opa(&t.roller_main, LV_OPA_TRANSP);
  lv_style_set_border_width(&t.roller_main, 0);
  lv_style_set_pad_all(&t.roller_main, 0);

  lv_style_set_bg_opa(&t.roller_selected, LV_OPA_COVER);
  lv_style_set_border_width(&t.roller_selected, 0);
  lv_style_set_radius(&t.roller_selected, UI_RADIUS_INNER);
  lv_style_set_pad_ver(&t.roller_selected, UI_ROLLER_PAD_V);

  lv_style_set_radius(&t.pill, UI_PILL_RADIUS);
  lv_style_set_border_width(&t.pill, 0);
  lv_style_set_pad_hor(&t.pill, UI_PILL_PAD_H);
  lv_style_set_pad_ver(&t.pill, UI_PILL_PAD_V);

  lv_style_set_radius(&t.dot_active, LV_RADIUS_CIRCLE);
  lv_style_set_border_width(&t.dot_active, 0);
  lv_style_set_radius(&t.dot_inactive, LV_RADIUS_CIRCLE);
  lv_style_set_border_width(&t.dot_inactive, 0);

  lv_style_set_radius(&t.modal, UI_RADIUS_CARD);
  lv_style_set_border_width(&t.modal, UI_BORDER_W);
  lv_style_set_pad_all(&t.modal, UI_CARD_PAD);
  lv_style_set_shadow_width(&t.modal, 0);

  lv_style_set_radius(&t.button_primary, UI_RADIUS_INNER);
  lv_style_set_border_width(&t.button_primary, 0);
  lv_style_set_pad_all(&t.button_primary, 0);
  lv_style_set_radius(&t.button_primary_pressed, UI_RADIUS_INNER);
  lv_style_set_border_width(&t.button_primary_pressed, 0);
  lv_style_set_pad_all(&t.button_primary_pressed, 0);

  lv_style_set_radius(&t.button_ghost, UI_RADIUS_INNER);
  lv_style_set_border_width(&t.button_ghost, UI_BORDER_W);
  lv_style_set_pad_all(&t.button_ghost, 0);
  lv_style_set_radius(&t.button_ghost_pressed, UI_RADIUS_INNER);
  lv_style_set_border_width(&t.button_ghost_pressed, UI_BORDER_W);
  lv_style_set_pad_all(&t.button_ghost_pressed, 0);

  lv_style_set_radius(&t.slider_track, LV_RADIUS_CIRCLE);
  lv_style_set_border_width(&t.slider_track, 0);
  lv_style_set_radius(&t.slider_indicator, LV_RADIUS_CIRCLE);
  lv_style_set_border_width(&t.slider_indicator, 0);
  lv_style_set_radius(&t.slider_knob, LV_RADIUS_CIRCLE);
  lv_style_set_border_width(&t.slider_knob, 0);
  lv_style_set_pad_all(&t.slider_knob, UI_SLIDER_KNOB_PAD);

  lv_style_set_radius(&t.switch_track, LV_RADIUS_CIRCLE);
  lv_style_set_border_width(&t.switch_track, UI_BORDER_W);
  lv_style_set_radius(&t.switch_indicator_off, LV_RADIUS_CIRCLE);
  lv_style_set_border_width(&t.switch_indicator_off, 0);
  lv_style_set_radius(&t.switch_indicator_on, LV_RADIUS_CIRCLE);
  lv_style_set_border_width(&t.switch_indicator_on, 0);
  lv_style_set_radius(&t.switch_knob, LV_RADIUS_CIRCLE);
  lv_style_set_border_width(&t.switch_knob, 0);
  lv_style_set_pad_all(&t.switch_knob, UI_SWITCH_KNOB_PAD);

  lv_style_set_radius(&t.chart, UI_CHART_RADIUS);
  lv_style_set_border_width(&t.chart, 0);
  lv_style_set_pad_all(&t.chart, 0);
  lv_style_set_bg_opa(&t.chart, LV_OPA_TRANSP);
  lv_style_set_line_width(&t.chart, UI_CHART_LINE_W);
}

void apply_role_styles(const Theme& t) {
  for (size_t i = 0; i < kRoleCount; ++i) {
    const UiColorRole role = static_cast<UiColorRole>(i);
    const lv_color_t color = role_color(role);
    lv_style_set_text_color(&g_theme.text_role[i], color);
    lv_style_set_bg_color(&g_theme.bg_role[i], color);
    lv_style_set_border_color(&g_theme.border_role[i], color);
  }
  (void)t;
}

void replace_text_role(lv_obj_t* obj, UiColorRole role,
                       lv_style_selector_t selector) {
  for (size_t i = 0; i < kRoleCount; ++i) {
    lv_obj_remove_style(obj, &g_theme.text_role[i], selector);
  }
  lv_obj_add_style(obj, &g_theme.text_role[static_cast<size_t>(role)], selector);
}

void replace_bg_role(lv_obj_t* obj, UiColorRole role,
                     lv_style_selector_t selector) {
  for (size_t i = 0; i < kRoleCount; ++i) {
    lv_obj_remove_style(obj, &g_theme.bg_role[i], selector);
  }
  lv_obj_add_style(obj, &g_theme.bg_role[static_cast<size_t>(role)], selector);
}

void replace_border_role(lv_obj_t* obj, UiColorRole role,
                         lv_style_selector_t selector) {
  for (size_t i = 0; i < kRoleCount; ++i) {
    lv_obj_remove_style(obj, &g_theme.border_role[i], selector);
  }
  lv_obj_add_style(obj, &g_theme.border_role[static_cast<size_t>(role)],
                   selector);
}

}  // namespace

lv_color_t role_color(UiColorRole role) {
  const Palette& p = g_theme.palette;
  switch (role) {
    case UiColorRole::Bg:
      return p.bg;
    case UiColorRole::StatusBg:
      return p.status_bg;
    case UiColorRole::Panel:
      return p.panel;
    case UiColorRole::PanelAlt:
      return p.panel_alt;
    case UiColorRole::Border:
      return p.border;
    case UiColorRole::Text:
      return p.text;
    case UiColorRole::Muted:
      return p.muted;
    case UiColorRole::Title:
      return p.title;
    case UiColorRole::Calendar:
      return p.calendar;
    case UiColorRole::MutedDim:
      return p.muted_dim;
    case UiColorRole::Accent:
      return p.accent;
    case UiColorRole::Green:
      return p.green;
    case UiColorRole::Red:
      return p.red;
    case UiColorRole::Amber:
      return p.amber;
    case UiColorRole::Orange:
      return p.orange;
    case UiColorRole::Blue:
      return p.blue;
    case UiColorRole::DarkText:
      return p.dark_text;
    case UiColorRole::GreenTint:
      return p.green_tint;
    case UiColorRole::AmberTint:
      return p.amber_tint;
    case UiColorRole::RedTint:
      return p.red_tint;
    case UiColorRole::AccentTint:
      return p.accent_tint;
    case UiColorRole::AqiOrange:
      return p.aqi_orange;
    case UiColorRole::AqiViolet:
      return p.aqi_violet;
    case UiColorRole::Count:
      break;
  }
  return p.text;
}

UiColorRole tint_role(UiColorRole role) {
  switch (role) {
    case UiColorRole::Green:
      return UiColorRole::GreenTint;
    case UiColorRole::Amber:
      return UiColorRole::AmberTint;
    case UiColorRole::Red:
      return UiColorRole::RedTint;
    default:
      return UiColorRole::PanelAlt;
  }
}

void set_text_role(lv_obj_t* obj, UiColorRole role,
                   lv_style_selector_t selector) {
  if (obj == nullptr) return;
  replace_text_role(obj, role, selector);
}

void set_bg_role(lv_obj_t* obj, UiColorRole role,
                 lv_style_selector_t selector) {
  if (obj == nullptr) return;
  replace_bg_role(obj, role, selector);
}

void set_border_role(lv_obj_t* obj, UiColorRole role,
                     lv_style_selector_t selector) {
  if (obj == nullptr) return;
  replace_border_role(obj, role, selector);
}

void set_text_role_if_changed(lv_obj_t* obj, UiColorRole role,
                              lv_style_selector_t selector) {
  if (obj == nullptr) return;
  if (!lv_color_eq(lv_obj_get_style_text_color(obj, selector),
                   role_color(role))) {
    replace_text_role(obj, role, selector);
  }
}

void set_bg_role_if_changed(lv_obj_t* obj, UiColorRole role,
                            lv_style_selector_t selector) {
  if (obj == nullptr) return;
  if (!lv_color_eq(lv_obj_get_style_bg_color(obj, selector), role_color(role))) {
    replace_bg_role(obj, role, selector);
  }
}

void theme_init() {
  init_component_styles();
  theme_apply(DisplayMode::Day);
}

void theme_apply(DisplayMode mode) {
  Theme& t = g_theme;
  t.mode = mode;
  t.night = mode == DisplayMode::Night;
  t.palette = make_palette(mode);
  const Palette& p = t.palette;

  apply_role_styles(t);

  lv_style_set_bg_color(&t.screen, p.bg);
  lv_style_set_bg_opa(&t.screen, LV_OPA_COVER);
  lv_style_set_text_color(&t.screen, p.text);

  lv_style_set_bg_color(&t.status, p.status_bg);
  lv_style_set_bg_opa(&t.status, LV_OPA_COVER);
  lv_style_set_text_color(&t.status, p.text);

  lv_style_set_bg_color(&t.card, p.panel);
  lv_style_set_bg_opa(&t.card, LV_OPA_COVER);
  lv_style_set_border_color(&t.card, p.border);
  lv_style_set_shadow_color(&t.card, ui_color(UI_COLOR_SHADOW));
  lv_style_set_text_color(&t.card, p.text);

  lv_style_set_bg_color(&t.divider, p.border);
  lv_style_set_bg_opa(&t.divider, LV_OPA_COVER);

  lv_style_set_text_color(&t.clock, p.text);

  lv_style_set_bg_color(&t.input, p.panel_alt);
  lv_style_set_border_color(&t.input, p.border);
  lv_style_set_text_color(&t.input, p.text);

  lv_style_set_text_color(&t.roller_main, p.text);
  lv_style_set_bg_color(&t.roller_selected, p.accent);
  lv_style_set_text_color(&t.roller_selected, p.dark_text);

  lv_style_set_bg_color(&t.pill, p.panel_alt);
  lv_style_set_bg_opa(&t.pill, LV_OPA_COVER);
  lv_style_set_text_color(&t.pill, p.text);

  lv_style_set_bg_color(&t.dot_active, p.accent);
  lv_style_set_bg_opa(&t.dot_active, LV_OPA_COVER);
  lv_style_set_bg_color(&t.dot_inactive, p.muted);
  lv_style_set_bg_opa(&t.dot_inactive, LV_OPA_40);

  lv_style_set_bg_color(&t.modal, p.panel_alt);
  lv_style_set_bg_opa(&t.modal, LV_OPA_COVER);
  lv_style_set_border_color(&t.modal, p.border);
  lv_style_set_shadow_color(&t.modal, ui_color(UI_COLOR_SHADOW));
  lv_style_set_text_color(&t.modal, p.text);

  lv_style_set_bg_color(&t.button_primary, p.accent);
  lv_style_set_bg_opa(&t.button_primary, LV_OPA_COVER);
  lv_style_set_text_color(&t.button_primary, p.dark_text);
  lv_style_set_bg_color(&t.button_primary_pressed,
                        lv_color_lighten(p.accent, UI_LIGHTEN_ACCENT));
  lv_style_set_bg_opa(&t.button_primary_pressed, LV_OPA_COVER);

  lv_style_set_bg_color(&t.button_ghost, p.panel_alt);
  lv_style_set_bg_opa(&t.button_ghost, LV_OPA_COVER);
  lv_style_set_border_color(&t.button_ghost, p.border);
  lv_style_set_text_color(&t.button_ghost, p.text);
  lv_style_set_bg_color(&t.button_ghost_pressed,
                        lv_color_lighten(p.panel_alt, UI_LIGHTEN_GHOST));
  lv_style_set_bg_opa(&t.button_ghost_pressed, LV_OPA_COVER);
  lv_style_set_border_color(&t.button_ghost_pressed, p.border);

  lv_style_set_bg_color(&t.slider_track, p.panel_alt);
  lv_style_set_bg_opa(&t.slider_track, LV_OPA_COVER);
  lv_style_set_bg_color(&t.slider_indicator, p.accent);
  lv_style_set_bg_opa(&t.slider_indicator, LV_OPA_COVER);
  lv_style_set_bg_color(&t.slider_knob, p.text);
  lv_style_set_bg_opa(&t.slider_knob, LV_OPA_COVER);

  lv_style_set_bg_color(&t.switch_track, p.panel_alt);
  lv_style_set_bg_opa(&t.switch_track, LV_OPA_COVER);
  lv_style_set_border_color(&t.switch_track, p.border);
  lv_style_set_bg_opa(&t.switch_indicator_off, LV_OPA_TRANSP);
  lv_style_set_bg_color(&t.switch_indicator_on, p.accent);
  lv_style_set_bg_opa(&t.switch_indicator_on, LV_OPA_COVER);
  lv_style_set_bg_color(&t.switch_knob, p.text);
  lv_style_set_bg_opa(&t.switch_knob, LV_OPA_COVER);

  lv_style_set_line_color(&t.chart, p.border);

  /* Styles are shared by many widgets; notify everything at once. */
  lv_obj_report_style_change(nullptr);

  // Widgets built on the default theme (keyboard) keep the palette they were
  // initialised with, so re-initialise it as well.
  lv_display_t* display = lv_display_get_default();
  if (display != nullptr) {
    lv_theme_default_init(display, p.accent, p.green, true, UI_FONT_CAPTION);
  }
}

Theme& theme() {
  return g_theme;
}

const Palette& palette() {
  return g_theme.palette;
}

}  // namespace ui
}  // namespace tablo
