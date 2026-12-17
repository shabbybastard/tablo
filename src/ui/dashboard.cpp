#include "dashboard.h"

#include <cstdio>
#include <cstring>
#include <ctime>

#include "core/date_format.h"
#include "core/miio.h"
#include "core/schedule.h"
#include "fonts/fonts.h"
#include "theme.h"
#include "ui_theme.h"
#include "widgets.h"

namespace tablo {
namespace ui {
namespace {
constexpr int32_t kClockLetterSpace = -2;
constexpr int32_t kClockMetaMaxWidth = 190;
constexpr int32_t kWeatherIconShiftCloud = -19;
constexpr int32_t kWeatherIconShiftRain = 0;
constexpr int32_t kWeatherIconShiftDefault = -8;
constexpr int32_t kWeatherIconSize = 42;
constexpr int32_t kWeatherCardPadBottom = 12;
constexpr int32_t kCalendarRowHeight = 28;
constexpr int32_t kCalendarRowGap = 4;
constexpr int32_t kCalendarTodaySize = 28;
constexpr int32_t kCalendarTodayRadius = 8;


/** Freshness text only when data is older than 3 minutes. */
void format_night_hint(const AppState& state, char* out, size_t out_size) {
  if (state.night_mode) {
    std::snprintf(out, out_size, "Ночной режим включён");
    return;
  }
  if (!state.schedule.enabled) {
    std::snprintf(out, out_size, "Ночной режим выключен");
    return;
  }
  char time[8] = {};
  if (state.display_mode == DisplayMode::Night) {
    format_hhmm(state.schedule.day_min, time, sizeof(time));
    std::snprintf(out, out_size, "Ночной режим до %s", time);
  } else {
    format_hhmm(state.schedule.night_min, time, sizeof(time));
    std::snprintf(out, out_size, "Ночной режим включится в %s", time);
  }
}

const char* weather_icon_glyph(const char* condition) {
  if (condition == nullptr) return "☁";
  if (std::strstr(condition, "Гроза") != nullptr) return "⚡";
  if (std::strstr(condition, "Снег") != nullptr ||
      std::strstr(condition, "Крупа") != nullptr) {
    return "❄";
  }
  if (std::strstr(condition, "Ливень") != nullptr ||
      std::strstr(condition, "Дождь") != nullptr ||
      std::strstr(condition, "дождь") != nullptr ||
      std::strstr(condition, "град") != nullptr) {
    return "☔";
  }
  if (std::strstr(condition, "Морось") != nullptr) return "☂";
  if (std::strstr(condition, "Ясно") != nullptr) return "☀";
  return "☁";
}

/* Center the visible ink of each weather glyph inside its 42 px box. The
 * icon font has an asymmetric line box: the cloud ink sits ~10 px below the
 * box centre, most other symbols ~4 px below, and the umbrella is centered.
 * Negative top padding shifts the content by half its value because the label
 * height (LV_SIZE_CONTENT) shrinks at the same time. */
int32_t weather_icon_pad_top(const char* glyph) {
  if (std::strcmp(glyph, "☁") == 0) return kWeatherIconShiftCloud;
  if (std::strcmp(glyph, "☔") == 0) return kWeatherIconShiftRain;
  return kWeatherIconShiftDefault;
}

struct CalendarInfo {
  int year = 1970;
  int month = 1;
  int day = 1;
  int weekday = 0;    // 0 = Sunday .. 6 = Saturday
  int first_col = 0;  // Monday-based column of day 1
  int days = 31;
  int rows = 5;
};

bool is_leap_year(int year) {
  return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

int days_in_month(int year, int month) {
  static const int kDays[12] = {31, 28, 31, 30, 31, 30,
                                31, 31, 30, 31, 30, 31};
  if (month < 1 || month > 12) return 30;
  if (month == 2 && is_leap_year(year)) return 29;
  return kDays[month - 1];
}

CalendarInfo date_to_calendar(int year, int month, int day) {
  CalendarInfo info;
  info.year = year;
  info.month = month;
  info.day = day;
  info.days = days_in_month(year, month);

  std::tm tm = {};
  tm.tm_year = year - 1900;
  tm.tm_mon = month - 1;
  tm.tm_mday = 1;
  tm.tm_hour = 12;
  tm.tm_isdst = -1;
  if (std::mktime(&tm) == static_cast<std::time_t>(-1)) {
    info.first_col = 0;
  } else {
    info.first_col = (tm.tm_wday + 6) % 7;
  }
  info.rows = (info.first_col + info.days + 6) / 7;

  tm.tm_mday = day;
  if (std::mktime(&tm) != static_cast<std::time_t>(-1)) {
    info.weekday = tm.tm_wday;
  }
  return info;
}

const char* month_name_ru(int month) {
  static const char* const kMonths[12] = {
      "Январь", "Февраль", "Март", "Апрель", "Май", "Июнь",
      "Июль", "Август", "Сентябрь", "Октябрь", "Ноябрь", "Декабрь"};
  if (month < 1 || month > 12) return "";
  return kMonths[month - 1];
}

void rebuild_clock_calendar(Dashboard& d, const CalendarInfo& info,
                            DateFormat date_format) {
  if (d.calendar == nullptr) return;
  d.calendar_year = info.year;
  d.calendar_month = info.month;
  d.calendar_day = info.day;
  d.calendar_format = date_format;

  char month_buffer[48] = {};
  std::snprintf(month_buffer, sizeof(month_buffer), "%s %d",
                month_name_ru(info.month), info.year);
  set_label_text(d.month_label, month_buffer);
  char date_buffer[48] = {};
  format_date_text(date_buffer, sizeof(date_buffer), info.day, info.month,
                   info.year, info.weekday, date_format);
  set_label_text_safe(d.weekday_label, date_buffer);

  lv_obj_clean(d.calendar);

  static const char* const kWeekdayShort[7] = {"Пн", "Вт", "Ср", "Чт",
                                               "Пт", "Сб", "Вс"};
  lv_obj_t* header = make_flex_row(d.calendar, 0);
  lv_obj_set_height(header, UI_CAPTION_LINE_H);
  lv_obj_set_flex_align(header, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_START);
  for (int i = 0; i < 7; ++i) {
    lv_obj_t* label = make_label(header, kWeekdayShort[i], nullptr);
    lv_obj_set_style_text_font(label, UI_FONT_CAPTION, 0);
    set_text_role(label, i < 5 ? UiColorRole::MutedDim : UiColorRole::Title);
    lv_obj_set_width(label, 0);
    lv_obj_set_flex_grow(label, 1);
    lv_obj_set_height(label, UI_CAPTION_LINE_H);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
  }

  char day_buffer[12] = {};
  for (int row = 0; row < info.rows; ++row) {
    lv_obj_t* week = make_flex_row(d.calendar, 0);
    lv_obj_set_height(week, kCalendarRowHeight);
    lv_obj_set_flex_align(week, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_START);
    for (int col = 0; col < 7; ++col) {
      lv_obj_t* cell = lv_obj_create(week);
      lv_obj_remove_style_all(cell);
      remove_flags(cell, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
      lv_obj_set_width(cell, 0);
      lv_obj_set_flex_grow(cell, 1);
      lv_obj_set_height(cell, kCalendarRowHeight);
      lv_obj_set_layout(cell, LV_LAYOUT_FLEX);
      lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_ROW);
      lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                            LV_FLEX_ALIGN_CENTER);

      const int day = row * 7 + col - info.first_col + 1;
      if (day < 1 || day > info.days) continue;
      std::snprintf(day_buffer, sizeof(day_buffer), "%d", day);
      if (day == info.day) {
        lv_obj_t* today = lv_obj_create(cell);
        lv_obj_remove_style_all(today);
        remove_flags(today, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(today, kCalendarTodaySize, kCalendarTodaySize);
        lv_obj_set_style_radius(today, kCalendarTodayRadius, 0);
        lv_obj_set_style_bg_opa(today, LV_OPA_COVER, 0);
        set_bg_role(today, UiColorRole::Accent);
        lv_obj_set_layout(today, LV_LAYOUT_FLEX);
        lv_obj_set_flex_flow(today, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(today, LV_FLEX_ALIGN_CENTER,
                              LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_t* label = make_label(today, day_buffer, nullptr);
        lv_obj_set_style_text_font(label, UI_FONT_CALENDAR_BOLD, 0);
        set_text_role(label, UiColorRole::DarkText);
        lv_obj_set_size(label, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
      } else {
        lv_obj_t* label = make_label(cell, day_buffer, nullptr);
        lv_obj_set_style_text_font(label, UI_FONT_CALENDAR, 0);
        set_text_role(label, col >= 5 ? UiColorRole::Muted
                                      : UiColorRole::Calendar);
        lv_obj_set_size(label, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
      }
    }
  }
}

lv_obj_t* add_stack_card(lv_obj_t* parent) {
  lv_obj_t* card = ui_card(parent);
  lv_obj_set_width(card, LV_PCT(100));
  lv_obj_set_flex_grow(card, 1);
  return card;
}

/* ----------------------------------------------------------------- cards */

void create_clock_card(Dashboard& d, lv_obj_t* parent) {
  lv_obj_t* card = add_stack_card(parent);
  lv_obj_set_style_pad_row(card, 0, 0);

  lv_obj_t* top = make_flex_row(card, UI_GAP);
  lv_obj_set_flex_align(top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  lv_obj_set_width(top, LV_PCT(100));

  d.clock_label = make_label(top, "00:00", nullptr);
  lv_obj_add_style(d.clock_label, &theme().clock, 0);
  lv_obj_set_style_text_letter_space(d.clock_label, kClockLetterSpace, 0);
  lv_obj_set_size(d.clock_label, LV_SIZE_CONTENT, LV_SIZE_CONTENT);

  lv_obj_t* right = make_flex_column(top, UI_GAP_INLINE);
  lv_obj_set_width(right, LV_SIZE_CONTENT);
  lv_obj_set_flex_align(right, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END,
                        LV_FLEX_ALIGN_START);
  d.month_label = make_label(right, "", nullptr);
  lv_obj_set_style_text_font(d.month_label, UI_FONT_BODY, 0);
  set_text_role(d.month_label, UiColorRole::Text);
  lv_obj_set_size(d.month_label, LV_SIZE_CONTENT, UI_BODY_LINE_H);
  lv_obj_set_style_max_width(d.month_label, kClockMetaMaxWidth, 0);
  lv_label_set_long_mode(d.month_label, LV_LABEL_LONG_MODE_DOTS);
  d.weekday_label = make_label(right, "", nullptr);
  lv_obj_set_style_text_font(d.weekday_label, UI_FONT_WEEKDAY, 0);
  set_text_role(d.weekday_label, UiColorRole::Muted);
  lv_obj_set_size(d.weekday_label, LV_SIZE_CONTENT, UI_WEEKDAY_LINE_H);
  lv_obj_set_style_max_width(d.weekday_label, kClockMetaMaxWidth, 0);
  lv_label_set_long_mode(d.weekday_label, LV_LABEL_LONG_MODE_DOTS);

  lv_obj_t* divider = ui_divider(card);
  lv_obj_set_style_margin_top(divider, UI_INNER_PAD, 0);
  lv_obj_set_style_margin_bottom(divider, UI_INNER_PAD, 0);

  lv_obj_t* calendar_slot = make_flex_column(card, 0);
  lv_obj_set_width(calendar_slot, LV_PCT(100));
  lv_obj_set_flex_grow(calendar_slot, 1);
  lv_obj_set_flex_align(calendar_slot, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  d.calendar = make_flex_column(calendar_slot, kCalendarRowGap);
  lv_obj_set_width(d.calendar, LV_PCT(100));

  lv_obj_t* footer = make_flex_column(card, UI_INNER_PAD);
  lv_obj_set_width(footer, LV_PCT(100));
  d.note_footer = footer;
  ui_divider(footer);
  d.note_label = make_label(footer, "", nullptr);
  lv_obj_set_style_text_font(d.note_label, UI_FONT_CAPTION, 0);
  set_text_role(d.note_label, UiColorRole::MutedDim);
  lv_obj_set_style_text_align(d.note_label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_width(d.note_label, LV_PCT(100));
  lv_obj_set_height(d.note_label, UI_CAPTION_LINE_H);
  lv_label_set_long_mode(d.note_label, LV_LABEL_LONG_MODE_DOTS);
}

void create_weather_card(Dashboard& d, lv_obj_t* parent) {
  lv_obj_t* card = add_stack_card(parent);
  lv_obj_set_style_pad_bottom(card, kWeatherCardPadBottom, 0);
  lv_obj_set_style_pad_row(card, UI_GAP, 0);
  lv_obj_t* head = ui_card_header_block(card, UI_GAP);
  lv_obj_t* header = ui_card_header_row(head);
  make_card_title(header, "ПОГОДА");
  lv_obj_t* status = ui_card_status_cluster(header);
  d.weather_status_label = ui_card_status_label(status, "Нет данных");
  d.weather_status_dot =
      make_status_dot_sized(status, UiColorRole::Muted, UI_DOT_SMALL);
  ui_divider(head);

  lv_obj_t* hero = make_flex_row(card, UI_GAP);
  lv_obj_set_flex_align(hero, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);

  lv_obj_t* hero_left = make_flex_row(hero, UI_GAP);
  lv_obj_set_width(hero_left, 0);
  lv_obj_set_flex_grow(hero_left, 1);
  lv_obj_set_flex_align(hero_left, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_START);

  d.weather_temp = make_label(hero_left, "--°", nullptr);
  lv_obj_set_style_text_font(d.weather_temp, UI_FONT_HERO, 0);
  set_text_role(d.weather_temp, UiColorRole::Text);
  lv_obj_set_size(d.weather_temp, LV_SIZE_CONTENT, LV_SIZE_CONTENT);

  lv_obj_t* summary = make_flex_column(hero_left, UI_GAP_INLINE);
  lv_obj_set_width(summary, 0);
  lv_obj_set_flex_grow(summary, 1);
  d.weather_condition = make_label(summary, "Нет данных", nullptr);
  lv_obj_set_style_text_font(d.weather_condition, UI_FONT_BODY, 0);
  set_text_role(d.weather_condition, UiColorRole::Text);
  lv_obj_set_size(d.weather_condition, LV_PCT(100), UI_BODY_LINE_H);
  lv_label_set_long_mode(d.weather_condition, LV_LABEL_LONG_MODE_DOTS);

  d.weather_feels = make_label(summary, "Ощущается как --°", nullptr);
  lv_obj_set_style_text_font(d.weather_feels, UI_FONT_CAPTION, 0);
  set_text_role(d.weather_feels, UiColorRole::Calendar);
  lv_obj_set_size(d.weather_feels, LV_PCT(100), UI_CAPTION_LINE_H);
  lv_label_set_long_mode(d.weather_feels, LV_LABEL_LONG_MODE_DOTS);

  lv_obj_t* icon_box = lv_obj_create(hero);
  lv_obj_remove_style_all(icon_box);
  remove_flags(icon_box, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_size(icon_box, kWeatherIconSize, kWeatherIconSize);
  lv_obj_set_layout(icon_box, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(icon_box, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(icon_box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER);
  d.weather_icon = make_label(icon_box, "☁", nullptr);
  lv_obj_set_style_text_font(d.weather_icon, UI_FONT_ICON_42, 0);
  set_text_role(d.weather_icon, UiColorRole::Muted);
  lv_obj_set_style_text_align(d.weather_icon, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_pad_top(d.weather_icon, weather_icon_pad_top("☁"), 0);
  lv_obj_set_size(d.weather_icon, LV_PCT(100), LV_SIZE_CONTENT);

  lv_obj_t* metrics = make_flex_row(card, UI_GAP);
  lv_obj_set_flex_align(metrics, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_START);
  lv_obj_set_width(metrics, LV_PCT(100));

  ui_metric_item(metrics, "ВЛАЖНОСТЬ", "%", &d.weather_humidity, 1);
  ui_metric_divider(metrics);
  ui_metric_item(metrics, "ВЕТЕР", "м/с", &d.weather_wind, 1);
  ui_metric_divider(metrics);

  lv_obj_t* aqi = make_flex_column(metrics, UI_GAP_INLINE);
  lv_obj_set_width(aqi, 0);
  lv_obj_set_flex_grow(aqi, 1);
  make_caption(aqi, "AQI");
  d.aqi_value = make_label(aqi, "--", nullptr);
  lv_obj_set_style_text_font(d.aqi_value, UI_FONT_METRIC, 0);
  set_text_role(d.aqi_value, UiColorRole::Muted);
  lv_obj_set_size(d.aqi_value, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
}

void create_purifier_card(Dashboard& d, lv_obj_t* parent) {
  lv_obj_t* card = add_stack_card(parent);
  lv_obj_set_style_pad_row(card, UI_GAP, 0);
  lv_obj_t* head = ui_card_header_block(card, UI_GAP);
  lv_obj_t* header = ui_card_header_row(head);
  make_card_title(header, "ОЧИСТИТЕЛЬ");
  lv_obj_t* state = ui_card_status_cluster(header);
  d.purifier_state = ui_card_status_label(state, "Норма");
  set_text_role(d.purifier_state, UiColorRole::Green);
  d.purifier_dot =
      make_status_dot_sized(state, UiColorRole::Green, UI_DOT_SMALL);
  ui_divider(head);

  lv_obj_t* metrics_slot = make_flex_column(card, 0);
  lv_obj_set_width(metrics_slot, LV_PCT(100));
  lv_obj_set_flex_grow(metrics_slot, 1);
  lv_obj_set_flex_align(metrics_slot, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_t* metrics = make_flex_row(metrics_slot, UI_GAP);
  lv_obj_set_flex_align(metrics, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_START);
  lv_obj_set_width(metrics, LV_PCT(100));

  lv_obj_t* temp = make_flex_column(metrics, UI_GAP_INLINE);
  lv_obj_set_width(temp, 0);
  lv_obj_set_flex_grow(temp, 1);
  make_caption(temp, "ТЕМПЕРАТУРА");
  d.purifier_temp = make_label(temp, "--°", nullptr);
  lv_obj_set_style_text_font(d.purifier_temp, UI_FONT_METRIC, 0);
  set_text_role(d.purifier_temp, UiColorRole::Text);
  lv_obj_set_size(d.purifier_temp, LV_SIZE_CONTENT, LV_SIZE_CONTENT);

  ui_metric_divider(metrics);
  ui_metric_item(metrics, "ВЛАЖНОСТЬ", "%", &d.purifier_humidity, 1);
  ui_metric_divider(metrics);
  ui_metric_item(metrics, "PM2.5", "мкг/м³", &d.purifier_pm, 1);

  d.purifier_mode = make_label(card, "Не настроено", nullptr);
  lv_obj_set_style_text_font(d.purifier_mode, UI_FONT_BODY, 0);
  set_text_role(d.purifier_mode, UiColorRole::Muted);
  lv_obj_set_size(d.purifier_mode, LV_PCT(100), UI_BODY_LINE_H);
  lv_label_set_long_mode(d.purifier_mode, LV_LABEL_LONG_MODE_DOTS);
}

}  // namespace

void dashboard_create(Dashboard& d, const DashboardLayout& layout,
                      lv_event_cb_t version_cb, lv_event_cb_t gesture_cb,
                      lv_event_cb_t menu_cb) {
  (void)gesture_cb;
  lv_obj_t* scr = ui_screen();
  d.screen = scr;

  ui_header_main(d.status, scr, menu_cb, version_cb);

  lv_obj_t* content = make_flex_column(scr, UI_GAP);
  lv_obj_set_width(content, LV_PCT(100));
  lv_obj_set_flex_grow(content, 1);

  const bool has_clock = layout.clock.w > 0 && layout.clock.h > 0;
  const bool has_weather = layout.weather.w > 0 && layout.weather.h > 0;
  const bool has_purifier = layout.purifier.w > 0 && layout.purifier.h > 0;

  if (has_clock && has_weather && has_purifier) {
    d.has_clock = d.has_weather = d.has_purifier = true;
    create_clock_card(d, content);
    lv_obj_t* row = make_flex_row(content, UI_GAP);
    lv_obj_set_flex_grow(row, 1);
    lv_obj_set_width(row, LV_PCT(100));
    create_weather_card(d, row);
    create_purifier_card(d, row);
  } else if (has_weather && has_purifier &&
             layout.weather.w >= 380 && layout.purifier.w >= 380) {
    d.has_weather = d.has_purifier = true;
    create_weather_card(d, content);
    create_purifier_card(d, content);
  } else if (has_weather && has_purifier) {
    d.has_weather = d.has_purifier = true;
    lv_obj_t* row = make_flex_row(content, UI_GAP);
    lv_obj_set_flex_grow(row, 1);
    lv_obj_set_width(row, LV_PCT(100));
    create_weather_card(d, row);
    create_purifier_card(d, row);
  } else if (has_clock) {
    d.has_clock = true;
    create_clock_card(d, content);
  } else if (has_weather) {
    d.has_weather = true;
    create_weather_card(d, content);
  } else if (has_purifier) {
    d.has_purifier = true;
    create_purifier_card(d, content);
  }
}

void dashboard_update(Dashboard& d, const AppState& state) {
  status_bar_update(d.status, state);

  char buffer[96];

  if (d.has_clock) {
    if (state.time.valid) {
      std::snprintf(buffer, sizeof(buffer), "%02u:%02u",
                    static_cast<unsigned>(state.time.hour),
                    static_cast<unsigned>(state.time.minute));
      set_label_text(d.clock_label, buffer);
      lv_obj_remove_flag(d.calendar, LV_OBJ_FLAG_HIDDEN);
      const std::time_t now = std::time(nullptr);
      const std::tm* local = std::localtime(&now);
      if (local != nullptr) {
        const int year = local->tm_year + 1900;
        const int month = local->tm_mon + 1;
        const int day = local->tm_mday;
        if (year != d.calendar_year || month != d.calendar_month ||
            day != d.calendar_day || state.date_format != d.calendar_format) {
          rebuild_clock_calendar(d, date_to_calendar(year, month, day),
                                 state.date_format);
        }
      }
    } else {
      /* System wall clock is not synced yet (offline/rescue): never show a
       * 1970 calendar; keep the clock placeholder and wait for time.valid. */
      set_label_text(d.clock_label, "00:00");
      set_label_text(d.month_label, "Время не получено");
      set_label_text(d.weekday_label, "");
      lv_obj_add_flag(d.calendar, LV_OBJ_FLAG_HIDDEN);
    }
    if (state.note_enabled && state.note[0] != '\0') {
      set_label_text_safe(d.note_label, state.note);
    } else {
      format_night_hint(state, buffer, sizeof(buffer));
      set_label_text_safe(d.note_label, buffer);
    }
  }

  if (d.has_weather) {
    const WeatherInfo& weather = state.weather;
    const bool valid = weather.valid;
    if (valid) {
      std::snprintf(buffer, sizeof(buffer), "%d°",
                    static_cast<int>(weather.temp_c));
      set_label_text(d.weather_temp, buffer);
      set_label_text_safe(d.weather_condition,
                          weather.condition[0] != '\0' ? weather.condition
                                                       : "Без данных");
      std::snprintf(buffer, sizeof(buffer), "Ощущается как %d°",
                    static_cast<int>(weather.feels_like_c));
      set_label_text(d.weather_feels, buffer);
      if (weather.humidity >= 0) {
        std::snprintf(buffer, sizeof(buffer), "%d",
                      static_cast<int>(weather.humidity));
      } else {
        std::snprintf(buffer, sizeof(buffer), "--");
      }
      set_label_text(d.weather_humidity, buffer);
      if (weather.wind_ms >= 0) {
        std::snprintf(buffer, sizeof(buffer), "%d",
                      static_cast<int>(weather.wind_ms));
      } else {
        std::snprintf(buffer, sizeof(buffer), "--");
      }
      set_label_text(d.weather_wind, buffer);
      if (weather.aqi >= 0) {
        std::snprintf(buffer, sizeof(buffer), "%d",
                      static_cast<int>(weather.aqi));
        set_label_text(d.aqi_value, buffer);
        set_text_role_if_changed(d.aqi_value, aqi_role(weather.aqi));
      } else {
        set_label_text(d.aqi_value, "--");
        set_text_role_if_changed(d.aqi_value, UiColorRole::Muted);
      }
    } else {
      set_label_text(d.weather_temp, "--°");
      set_label_text_safe(d.weather_condition,
                          weather.status[0] != '\0' ? weather.status
                                                    : "Нет данных");
      set_label_text(d.weather_feels, "Ощущается как --°");
      set_label_text(d.weather_humidity, "--");
      set_label_text(d.weather_wind, "--");
      set_label_text(d.aqi_value, "--");
      set_text_role_if_changed(d.aqi_value, UiColorRole::Muted);
    }

    const char* weather_glyph =
        weather_icon_glyph(valid ? weather.condition : "");
    set_label_text(d.weather_icon, weather_glyph);
    const int32_t icon_pad = weather_icon_pad_top(weather_glyph);
    if (lv_obj_get_style_pad_top(d.weather_icon, 0) != icon_pad) {
      lv_obj_set_style_pad_top(d.weather_icon, icon_pad, 0);
    }

    char stale_buffer[32] = {};
    const char* status_text = "Актуально";
    UiColorRole weather_status_role = UiColorRole::Green;
    if (!valid) {
      status_text = "нет связи";
      weather_status_role = UiColorRole::Red;
    } else if (format_freshness(state.uptime_s, weather.updated_uptime_s,
                                stale_buffer, sizeof(stale_buffer))) {
      status_text = stale_buffer;
      weather_status_role = UiColorRole::Amber;
    }
    set_label_text_safe(d.weather_status_label, status_text);
    set_text_role_if_changed(d.weather_status_label, weather_status_role);
    set_bg_role_if_changed(d.weather_status_dot, weather_status_role);
  }

  if (d.has_purifier) {
    const ExternalInfo& ext = state.external;

    if (ext.valid && ext.temperature_valid) {
      std::snprintf(buffer, sizeof(buffer), "%d°",
                    static_cast<int>(ext.temperature));
    } else {
      std::snprintf(buffer, sizeof(buffer), "--°");
    }
    set_label_text(d.purifier_temp, buffer);

    if (ext.valid && ext.humidity_valid) {
      std::snprintf(buffer, sizeof(buffer), "%d",
                    static_cast<int>(ext.humidity));
    } else {
      std::snprintf(buffer, sizeof(buffer), "--");
    }
    set_label_text(d.purifier_humidity, buffer);

    if (ext.valid && ext.pm25 >= 0) {
      std::snprintf(buffer, sizeof(buffer), "%d",
                    static_cast<int>(ext.pm25));
    } else {
      std::snprintf(buffer, sizeof(buffer), "--");
    }
    set_label_text(d.purifier_pm, buffer);
    set_text_role_if_changed(
        d.purifier_pm, pm25_role(ext.valid ? ext.pm25 : -1));

    if (!ext.enabled) {
      set_label_text(d.purifier_mode, "Выключено");
    } else if (!ext.configured) {
      set_label_text(d.purifier_mode, "Не настроено");
    } else if (ext.valid) {
      if (ext.power_valid && !ext.power) {
        set_label_text(d.purifier_mode, "Выключен");
      } else {
        size_t used = 0;
        buffer[0] = '\0';
        auto append_part = [&](const char* format, int value) {
          if (used >= sizeof(buffer) - 1) return;
          const int written = std::snprintf(
              buffer + used, sizeof(buffer) - used, format, value);
          if (written <= 0) return;
          if (static_cast<size_t>(written) >= sizeof(buffer) - used) {
            buffer[sizeof(buffer) - 1] = '\0';
            used = sizeof(buffer) - 1;
            return;
          }
          used += static_cast<size_t>(written);
        };
        if (ext.mode >= 0) {
          const char* mode_text = miio_mode_text(ext.mode);
          const int written = std::snprintf(buffer, sizeof(buffer), "%s",
                                            mode_text != nullptr ? mode_text : "");
          if (written > 0) {
            used = static_cast<size_t>(written) < sizeof(buffer)
                       ? static_cast<size_t>(written)
                       : sizeof(buffer) - 1;
            buffer[used] = '\0';
          }
        }
        if (ext.fan_level >= 0) {
          if (used > 0) {
            append_part(" · %d", static_cast<int>(ext.fan_level));
          } else {
            const char* text = "Вентилятор";
            const int written = std::snprintf(buffer, sizeof(buffer), "%s",
                                              text);
            if (written > 0) {
              used = static_cast<size_t>(written) < sizeof(buffer)
                         ? static_cast<size_t>(written)
                         : sizeof(buffer) - 1;
              buffer[used] = '\0';
              append_part(" %d", static_cast<int>(ext.fan_level));
            }
          }
        }
        if (ext.filter_life >= 0) {
          append_part(used > 0 ? " · Фильтр %d%%" : "Фильтр %d%%",
                      static_cast<int>(ext.filter_life));
        }
        if (buffer[0] == '\0') {
          std::snprintf(buffer, sizeof(buffer), "Фильтр --");
        }
        set_label_text(d.purifier_mode, buffer);
      }
    } else {
      set_label_text_safe(d.purifier_mode,
                          ext.status[0] != '\0' ? ext.status : "Ожидание опроса");
    }

    char stale_buffer[32] = {};
    const bool stale = ext.valid &&
        format_freshness(state.uptime_s, ext.updated_uptime_s, stale_buffer,
                         sizeof(stale_buffer));
    const char* state_text = "Норма";
    UiColorRole state_color = UiColorRole::Green;
    if (!ext.enabled) {
      state_text = "Выключено";
      state_color = UiColorRole::Muted;
    } else if (!ext.configured) {
      state_text = "Не настроено";
      state_color = UiColorRole::Red;
    } else if (stale) {
      state_text = stale_buffer;
      state_color = UiColorRole::Amber;
    } else if (ext.valid) {
      if (ext.online) {
        state_text = "Норма";
        state_color = UiColorRole::Green;
      } else {
        state_text = "Нет связи";
        state_color = UiColorRole::Red;
      }
    } else {
      state_text = ext.status[0] != '\0' ? ext.status : "Ожидание опроса";
      state_color = UiColorRole::Amber;
    }
    set_label_text_safe(d.purifier_state, state_text);
    set_text_role_if_changed(d.purifier_state, state_color);
    set_bg_role_if_changed(d.purifier_dot, state_color);
  }
}

#ifdef TABLO_UI_TEST
int dashboard_calendar_rows(int year, int month, int day) {
  return date_to_calendar(year, month, day).rows;
}

void dashboard_set_calendar_date(Dashboard& dash, int year, int month, int day,
                                 DateFormat format) {
  rebuild_clock_calendar(dash, date_to_calendar(year, month, day), format);
}
#endif

}  // namespace ui
}  // namespace tablo
