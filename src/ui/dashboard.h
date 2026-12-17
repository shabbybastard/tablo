#pragma once

#include <cstdint>

#include <lvgl.h>

#include "core/app_state.h"
#include "status_bar.h"

namespace tablo {
namespace ui {

/** Placement of one card inside a home screen. w/h = 0 skips the card. */
struct CardRect {
  int32_t x = 0;
  int32_t y = 0;
  int32_t w = 0;
  int32_t h = 0;
};

/** Cards owned by the first home page. */
struct DashboardLayout {
  CardRect clock{};
  CardRect weather{};
  CardRect purifier{};
};

struct Dashboard {
  lv_obj_t* screen = nullptr;
  StatusBar status;

  bool has_clock = false;
  bool has_weather = false;
  bool has_purifier = false;

  lv_obj_t* clock_label = nullptr;
  lv_obj_t* month_label = nullptr;
  lv_obj_t* weekday_label = nullptr;
  lv_obj_t* calendar = nullptr;
  lv_obj_t* note_label = nullptr;
  lv_obj_t* note_footer = nullptr;
  int calendar_year = 0;
  int calendar_month = 0;
  int calendar_day = 0;
  DateFormat calendar_format = DateFormat::DayMonthWeekday;

  lv_obj_t* purifier_dot = nullptr;
  lv_obj_t* purifier_state = nullptr;
  lv_obj_t* purifier_temp = nullptr;
  lv_obj_t* purifier_humidity = nullptr;
  lv_obj_t* purifier_pm = nullptr;
  lv_obj_t* purifier_mode = nullptr;

  lv_obj_t* weather_icon = nullptr;
  lv_obj_t* weather_temp = nullptr;
  lv_obj_t* weather_condition = nullptr;
  lv_obj_t* weather_feels = nullptr;
  lv_obj_t* weather_humidity = nullptr;
  lv_obj_t* weather_wind = nullptr;
  lv_obj_t* aqi_value = nullptr;
  lv_obj_t* weather_status_dot = nullptr;
  lv_obj_t* weather_status_label = nullptr;
};

void dashboard_create(Dashboard& dash, const DashboardLayout& layout,
                      lv_event_cb_t version_cb, lv_event_cb_t gesture_cb,
                      lv_event_cb_t menu_cb);
void dashboard_update(Dashboard& dash, const AppState& state);

#ifdef TABLO_UI_TEST
int dashboard_calendar_rows(int year, int month, int day);
void dashboard_set_calendar_date(Dashboard& dash, int year, int month,
                                  int day,
                                  DateFormat format = DateFormat::DayMonthWeekday);
#endif

}  // namespace ui
}  // namespace tablo
