#include "dashboard.h"

#include <cstdio>

#include "core/miio.h"
#include "theme.h"
#include "widgets.h"

namespace tablo {
namespace ui {
namespace {

constexpr int kCardW = 222;
constexpr int kCardH = 206;
constexpr int kCardX1 = 12;
constexpr int kCardX2 = 246;
constexpr int kCardY1 = 48;
constexpr int kCardY2 = 266;

void set_long_label(lv_obj_t* label, int32_t width, int32_t height,
                    lv_label_long_mode_t mode,
                    lv_text_align_t align = LV_TEXT_ALIGN_LEFT) {
  lv_obj_set_size(label, width, height);
  lv_label_set_long_mode(label, mode);
  lv_obj_set_style_text_align(label, align, 0);
}

lv_obj_t* make_vdivider(lv_obj_t* parent, int32_t x, int32_t y,
                        int32_t height) {
  lv_obj_t* line = lv_obj_create(parent);
  lv_obj_remove_style_all(line);
  lv_obj_add_flag(line, LV_OBJ_FLAG_EVENT_BUBBLE);
  lv_obj_add_style(line, &theme().divider, 0);
  lv_obj_set_pos(line, x, y);
  lv_obj_set_size(line, 1, height);
  remove_flags(line, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  return line;
}

const char* weather_symbol(int16_t code) {
  if (code < 0) return "";
  if (code == 0 || code == 1 || code == 2) return "\xE2\x98\x80";  // ☀
  if (code == 3) return "\xE2\x98\x81";                            // ☁
  if (code == 45 || code == 48) return "\xE2\x89\x8B";             // ≋ fog
  if (code >= 51 && code <= 57) return "\xE2\x98\x82";             // ☂ drizzle
  if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82)) {
    return "\xE2\x98\x94";                                         // ☔ rain
  }
  if ((code >= 71 && code <= 77) || (code >= 85 && code <= 86)) {
    return "\xE2\x9D\x84";                                         // ❄ snow
  }
  if (code >= 95) return "\xE2\x9A\xA1";                           // ⚡ storm
  return "\xE2\x98\x81";
}

/** 0 unknown/disabled, 1 clean, 2 normal, 3 moderate, 4 bad. */
int purifier_band(int pm25) {
  if (pm25 < 0) return 0;
  if (pm25 <= 15) return 1;
  if (pm25 <= 35) return 2;
  if (pm25 <= 55) return 3;
  return 4;
}

lv_color_t purifier_color(int band) {
  if (band == 1) return palette().green;
  if (band == 2) return palette().accent;
  if (band == 3) return palette().amber;
  if (band == 4) return palette().red;
  return palette().muted;
}

void format_age(uint32_t uptime_s, uint32_t updated_uptime_s, char* out,
                size_t out_size, const char* prefix) {
  uint32_t age = 0;
  if (uptime_s >= updated_uptime_s) {
    age = uptime_s - updated_uptime_s;
  }
  if (age < 60) {
    std::snprintf(out, out_size, "%sтолько что", prefix);
  } else if (age < 3600) {
    std::snprintf(out, out_size, "%s%u мин назад", prefix,
                  static_cast<unsigned>(age / 60U));
  } else {
    std::snprintf(out, out_size, "%s%u ч назад", prefix,
                  static_cast<unsigned>(age / 3600U));
  }
}

}  // namespace

void dashboard_create(Dashboard& d, lv_event_cb_t version_cb,
                      lv_event_cb_t gesture_cb, lv_event_cb_t menu_cb) {
  lv_obj_t* scr = lv_obj_create(nullptr);
  lv_obj_remove_style_all(scr);
  lv_obj_add_style(scr, &theme().screen, 0);
  remove_flags(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_scrollbar_mode(scr, LV_SCROLLBAR_MODE_OFF);
  if (gesture_cb != nullptr) {
    lv_obj_add_event_cb(scr, gesture_cb, LV_EVENT_GESTURE, nullptr);
  }
  d.screen = scr;

  status_bar_create(d.status, scr, "⚙", menu_cb, version_cb, true);

  /* ---------------------------------------------------------------- clock */
  lv_obj_t* clock_card = make_card(scr, kCardX1, kCardY1, 456, kCardH);

  lv_obj_t* clock_caption = make_label(clock_card, "СЕЙЧАС", &theme().muted14);
  lv_obj_set_pos(clock_caption, 14, 10);
  lv_obj_set_style_text_letter_space(clock_caption, 2, 0);

  d.clock_label = make_label(clock_card, "--:--", &theme().clock);
  lv_obj_set_pos(d.clock_label, 14, 58);
  set_long_label(d.clock_label, 428, 110, LV_LABEL_LONG_MODE_CLIP,
                 LV_TEXT_ALIGN_CENTER);

  d.date_label = make_label(clock_card, "Время не получено",
                            &theme().text18);
  lv_obj_set_pos(d.date_label, 14, 145);
  set_long_label(d.date_label, 428, 26, LV_LABEL_LONG_MODE_DOTS,
                 LV_TEXT_ALIGN_CENTER);
  lv_obj_set_style_text_color(d.date_label, palette().muted, 0);

  make_divider(clock_card, 14, 180, 428);

  d.note_label = make_label(clock_card, "Нет заметки", &theme().muted14);
  lv_obj_set_pos(d.note_label, 14, 184);
  set_long_label(d.note_label, 428, 18, LV_LABEL_LONG_MODE_DOTS,
                 LV_TEXT_ALIGN_CENTER);

  /* -------------------------------------------------------------- weather */
  lv_obj_t* weather_card = make_card(scr, kCardX1, kCardY2, kCardW, kCardH);

  lv_obj_t* weather_caption = make_label(weather_card, "ПОГОДА",
                                          &theme().muted14);
  lv_obj_set_pos(weather_caption, 14, 10);
  lv_obj_set_style_text_letter_space(weather_caption, 2, 0);

  d.weather_temp = make_label(weather_card, "--°", &theme().text28);
  lv_obj_set_pos(d.weather_temp, 14, 31);
  set_long_label(d.weather_temp, 78, 34, LV_LABEL_LONG_MODE_CLIP);

  d.weather_icon = make_label(weather_card, "", &theme().text18);
  lv_obj_set_pos(d.weather_icon, 94, 36);
  set_long_label(d.weather_icon, 26, 24, LV_LABEL_LONG_MODE_CLIP);

  d.weather_condition = make_label(weather_card, "Нет данных",
                                    &theme().text18);
  lv_obj_set_pos(d.weather_condition, 124, 36);
  set_long_label(d.weather_condition, 84, 24, LV_LABEL_LONG_MODE_DOTS);

  d.weather_feels = make_label(weather_card, "Ощущается как --°",
                                &theme().muted14);
  lv_obj_set_pos(d.weather_feels, 14, 70);
  set_long_label(d.weather_feels, 194, 20, LV_LABEL_LONG_MODE_DOTS);

  lv_obj_t* humidity_caption = make_label(weather_card, "ВЛАЖНОСТЬ",
                                           &theme().muted14);
  lv_obj_set_pos(humidity_caption, 14, 90);
  set_long_label(humidity_caption, 97, 17, LV_LABEL_LONG_MODE_DOTS,
                 LV_TEXT_ALIGN_CENTER);

  lv_obj_t* wind_caption = make_label(weather_card, "ВЕТЕР",
                                       &theme().muted14);
  lv_obj_set_pos(wind_caption, 111, 90);
  set_long_label(wind_caption, 97, 17, LV_LABEL_LONG_MODE_DOTS,
                 LV_TEXT_ALIGN_CENTER);

  make_vdivider(weather_card, 111, 92, 36);

  d.weather_humidity = make_label(weather_card, "--%", &theme().text18);
  lv_obj_set_pos(d.weather_humidity, 14, 107);
  set_long_label(d.weather_humidity, 97, 24, LV_LABEL_LONG_MODE_CLIP,
                 LV_TEXT_ALIGN_CENTER);

  d.weather_wind = make_label(weather_card, "-- м/с", &theme().text18);
  lv_obj_set_pos(d.weather_wind, 111, 107);
  set_long_label(d.weather_wind, 97, 24, LV_LABEL_LONG_MODE_CLIP,
                 LV_TEXT_ALIGN_CENTER);

  make_divider(weather_card, 14, 132, 194);

  d.aqi_dot = make_dot(weather_card, 14, 150, 10, palette().muted);
  d.aqi_label = make_label(weather_card, "AQI --", &theme().text18);
  lv_obj_set_pos(d.aqi_label, 32, 144);
  set_long_label(d.aqi_label, 88, 24, LV_LABEL_LONG_MODE_CLIP);

  d.aqi_pill = lv_obj_create(weather_card);
  lv_obj_remove_style_all(d.aqi_pill);
  lv_obj_add_style(d.aqi_pill, &theme().pill, 0);
  lv_obj_set_pos(d.aqi_pill, 124, 143);
  lv_obj_set_size(d.aqi_pill, 84, 26);
  lv_obj_set_style_bg_color(d.aqi_pill, palette().muted, 0);
  remove_flags(d.aqi_pill, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

  d.aqi_pill_label = make_label(d.aqi_pill, "нет данных", &theme().text14);
  lv_obj_set_size(d.aqi_pill_label, 80, 20);
  lv_obj_set_style_text_align(d.aqi_pill_label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(d.aqi_pill_label);

  d.weather_updated = make_label(weather_card, "Обновлено только что",
                                  &theme().muted14);
  lv_obj_set_pos(d.weather_updated, 14, 184);
  set_long_label(d.weather_updated, 194, 18, LV_LABEL_LONG_MODE_DOTS);

  /* ------------------------------------------------------------ purifier */
  lv_obj_t* purifier_card = make_card(scr, kCardX2, kCardY2, kCardW, kCardH);

  lv_obj_t* purifier_caption = make_label(purifier_card, "ОЧИСТИТЕЛЬ",
                                           &theme().muted14);
  lv_obj_set_pos(purifier_caption, 14, 10);
  lv_obj_set_style_text_letter_space(purifier_caption, 2, 0);

  d.purifier_dot = make_dot(purifier_card, 196, 15, 10, palette().muted);

  d.purifier_temp = make_label(purifier_card, "--°", &theme().text28);
  lv_obj_set_pos(d.purifier_temp, 14, 37);
  set_long_label(d.purifier_temp, 92, 34, LV_LABEL_LONG_MODE_CLIP,
                 LV_TEXT_ALIGN_CENTER);

  d.purifier_humidity = make_label(purifier_card, "--%", &theme().text28);
  lv_obj_set_pos(d.purifier_humidity, 116, 37);
  set_long_label(d.purifier_humidity, 92, 34, LV_LABEL_LONG_MODE_CLIP,
                 LV_TEXT_ALIGN_CENTER);

  lv_obj_t* temp_caption = make_label(purifier_card, "ТЕМПЕРАТУРА",
                                       &theme().muted14);
  lv_obj_set_pos(temp_caption, 14, 72);
  lv_obj_set_style_text_letter_space(temp_caption, -1, 0);
  set_long_label(temp_caption, 97, 17, LV_LABEL_LONG_MODE_DOTS,
                 LV_TEXT_ALIGN_CENTER);

  lv_obj_t* humidity_caption2 = make_label(purifier_card, "ВЛАЖНОСТЬ",
                                            &theme().muted14);
  lv_obj_set_pos(humidity_caption2, 111, 72);
  lv_obj_set_style_text_letter_space(humidity_caption2, -1, 0);
  set_long_label(humidity_caption2, 97, 17, LV_LABEL_LONG_MODE_DOTS,
                 LV_TEXT_ALIGN_CENTER);

  d.purifier_mode = make_label(purifier_card, "Не настроено",
                                &theme().muted14);
  lv_obj_set_pos(d.purifier_mode, 14, 110);
  set_long_label(d.purifier_mode, 194, 18, LV_LABEL_LONG_MODE_DOTS);

  make_divider(purifier_card, 14, 138, 194);

  d.purifier_pm_dot = make_dot(purifier_card, 14, 154, 10, palette().muted);
  lv_obj_t* pm_caption = make_label(purifier_card, "PM2.5",
                                     &theme().muted14);
  lv_obj_set_pos(pm_caption, 32, 151);
  set_long_label(pm_caption, 48, 20, LV_LABEL_LONG_MODE_CLIP);

  d.purifier_pm = make_label(purifier_card, "--", &theme().text28);
  lv_obj_set_pos(d.purifier_pm, 72, 142);
  set_long_label(d.purifier_pm, 54, 34, LV_LABEL_LONG_MODE_CLIP,
                 LV_TEXT_ALIGN_RIGHT);

  d.purifier_unit = make_label(purifier_card, "мкг/м3", &theme().muted14);
  lv_obj_set_pos(d.purifier_unit, 140, 151);
  set_long_label(d.purifier_unit, 76, 20, LV_LABEL_LONG_MODE_CLIP);

  d.purifier_status = make_label(purifier_card, "Ожидание опроса",
                                  &theme().muted14);
  lv_obj_set_pos(d.purifier_status, 14, 184);
  set_long_label(d.purifier_status, 194, 18, LV_LABEL_LONG_MODE_DOTS);
}

void dashboard_update(Dashboard& d, const AppState& state) {
  status_bar_update(d.status, state);
  const Palette& p = palette();
  const bool mode_changed = d.last_mode != theme().mode;

  /* Clock + date. */
  char buffer[96];
  if (state.time.valid) {
    std::snprintf(buffer, sizeof(buffer), "%02u:%02u",
                  static_cast<unsigned>(state.time.hour),
                  static_cast<unsigned>(state.time.minute));
    set_label_text(d.clock_label, buffer);
    if (state.time.date_text[0] != '\0') {
      set_label_text_safe(d.date_label, state.time.date_text);
    } else {
      set_label_text(d.date_label, "Дата не получена");
    }
  } else {
    set_label_text(d.clock_label, "--:--");
    set_label_text(d.date_label, "Время не получено");
  }

  /* Weather. */
  const bool weather_valid = state.weather.valid;
  if (weather_valid) {
    std::snprintf(buffer, sizeof(buffer), "%d°",
                  static_cast<int>(state.weather.temp_c));
    set_label_text(d.weather_temp, buffer);
    set_label_text_safe(d.weather_icon,
                        weather_symbol(state.weather.weather_code));
    set_label_text_safe(d.weather_condition,
                        state.weather.condition[0] != '\0'
                            ? state.weather.condition
                            : "Без данных");
    std::snprintf(buffer, sizeof(buffer), "Ощущается как %d°",
                  static_cast<int>(state.weather.feels_like_c));
    set_label_text(d.weather_feels, buffer);

    if (state.weather.humidity >= 0) {
      std::snprintf(buffer, sizeof(buffer), "%d%%",
                    static_cast<int>(state.weather.humidity));
      set_label_text(d.weather_humidity, buffer);
    } else {
      set_label_text(d.weather_humidity, "--%");
    }

    if (state.weather.wind_ms >= 0) {
      std::snprintf(buffer, sizeof(buffer), "%d м/с",
                    static_cast<int>(state.weather.wind_ms));
      set_label_text(d.weather_wind, buffer);
    } else {
      set_label_text(d.weather_wind, "-- м/с");
    }

    if (state.weather.aqi >= 0) {
      std::snprintf(buffer, sizeof(buffer), "AQI %d",
                    static_cast<int>(state.weather.aqi));
      set_label_text(d.aqi_label, buffer);
      set_label_text_safe(d.aqi_pill_label, aqi_text(state.weather.aqi));
    } else {
      set_label_text(d.aqi_label, "AQI --");
      set_label_text(d.aqi_pill_label, "нет данных");
    }

    if (state.weather.updated_uptime_s != 0) {
      format_age(state.uptime_s, state.weather.updated_uptime_s, buffer,
                 sizeof(buffer), "Обновлено ");
    } else {
      std::snprintf(buffer, sizeof(buffer), "Обновлено только что");
    }
    set_label_text(d.weather_updated, buffer);
  } else {
    set_label_text(d.weather_temp, "--°");
    set_label_text(d.weather_icon, "");
    set_label_text_safe(d.weather_condition,
                        state.weather.status[0] != '\0'
                            ? state.weather.status
                            : "Нет данных");
    set_label_text(d.weather_feels, "Ощущается как --°");
    set_label_text(d.weather_humidity, "--%");
    set_label_text(d.weather_wind, "-- м/с");
    set_label_text(d.aqi_label, "AQI --");
    set_label_text(d.aqi_pill_label, "нет данных");
    set_label_text_safe(d.weather_updated,
                        state.weather.status[0] != '\0'
                            ? state.weather.status
                            : "Нет данных");
  }

  if (mode_changed || weather_valid != d.last_weather_valid ||
      state.weather.aqi != d.last_aqi) {
    const bool air_valid = weather_valid && state.weather.aqi >= 0;
    const lv_color_t air = air_valid ? aqi_color(state.weather.aqi) : p.muted;
    lv_obj_set_style_bg_color(d.aqi_dot, air, 0);
    lv_obj_set_style_bg_color(d.aqi_pill, air, 0);
    lv_obj_set_style_text_color(d.aqi_pill_label,
                                air_valid ? p.dark_text : p.text, 0);
    d.last_weather_valid = weather_valid;
    d.last_aqi = state.weather.aqi;
  }

  set_label_text_safe(d.note_label,
                      state.note[0] != '\0' ? state.note : "Нет заметки");

  /* ---------------------------------------------------------- purifier */
  const ExternalInfo& ext = state.external;
  const int band = ext.valid ? purifier_band(ext.pm25) : 0;

  if (ext.valid && ext.temperature_valid) {
    std::snprintf(buffer, sizeof(buffer), "%d°",
                  static_cast<int>(ext.temperature));
    set_label_text(d.purifier_temp, buffer);
  } else {
    set_label_text(d.purifier_temp, "--°");
  }

  if (ext.valid && ext.humidity_valid) {
    std::snprintf(buffer, sizeof(buffer), "%d%%",
                  static_cast<int>(ext.humidity));
    set_label_text(d.purifier_humidity, buffer);
  } else {
    set_label_text(d.purifier_humidity, "--%");
  }

  if (ext.valid && ext.pm25 >= 0) {
    std::snprintf(buffer, sizeof(buffer), "%d", static_cast<int>(ext.pm25));
    set_label_text(d.purifier_pm, buffer);
  } else {
    set_label_text(d.purifier_pm, "--");
  }

  if (!ext.enabled) {
    set_label_text(d.purifier_mode, "Выключено");
    set_label_text(d.purifier_status, "Опрос выключен");
  } else if (!ext.configured) {
    set_label_text(d.purifier_mode, "Не настроено");
    set_label_text(d.purifier_status, "Задайте IP и токен");
  } else if (ext.valid) {
    if (ext.power_valid && !ext.power) {
      set_label_text(d.purifier_mode, "Выключен");
    } else {
      size_t used = 0;
      buffer[0] = '\0';
      if (ext.mode >= 0) {
        const int written = std::snprintf(
            buffer, sizeof(buffer), "%s", miio_mode_text(ext.mode));
        if (written > 0) used = static_cast<size_t>(written);
      }
      if (ext.fan_level >= 0) {
        const int written = std::snprintf(
            buffer + used, sizeof(buffer) - used, "%s%d",
            used > 0 ? " · " : "Вентилятор ", static_cast<int>(ext.fan_level));
        if (written > 0) used += static_cast<size_t>(written);
      }
      if (ext.filter_life >= 0) {
        std::snprintf(buffer + used, sizeof(buffer) - used, "%sФильтр %d%%",
                      used > 0 ? " · " : "",
                      static_cast<int>(ext.filter_life));
      }
      if (buffer[0] == '\0') {
        std::snprintf(buffer, sizeof(buffer), "Фильтр --");
      }
      set_label_text(d.purifier_mode, buffer);
    }

    if (ext.online) {
      format_age(state.uptime_s, ext.updated_uptime_s, buffer, sizeof(buffer),
                 "Обновлено ");
      set_label_text(d.purifier_status, buffer);
    } else if (state.uptime_s >= ext.updated_uptime_s &&
               state.uptime_s - ext.updated_uptime_s >= 60U) {
      std::snprintf(buffer, sizeof(buffer), "Нет связи · %u мин",
                    static_cast<unsigned>(
                        (state.uptime_s - ext.updated_uptime_s) / 60U));
      set_label_text(d.purifier_status, buffer);
    } else {
      set_label_text(d.purifier_status, "Нет связи");
    }
  } else {
    set_label_text_safe(d.purifier_mode,
                        ext.status[0] != '\0' ? ext.status : "Ожидание опроса");
    set_label_text(d.purifier_status, "Ещё не опрашивался");
  }

  if (mode_changed || band != d.last_purifier_band ||
      ext.online != d.last_purifier_online ||
      ext.enabled != d.last_purifier_enabled ||
      ext.configured != d.last_purifier_configured) {
    const lv_color_t pm_color = purifier_color(band);
    lv_obj_set_style_text_color(d.purifier_pm, pm_color, 0);
    lv_obj_set_style_bg_color(d.purifier_pm_dot, pm_color, 0);
    lv_color_t dot = p.muted;
    if (ext.enabled && ext.configured) {
      dot = ext.online ? p.green : (ext.valid ? p.amber : p.red);
    }
    lv_obj_set_style_bg_color(d.purifier_dot, dot, 0);
    d.last_purifier_band = band;
    d.last_purifier_online = ext.online;
    d.last_purifier_enabled = ext.enabled;
    d.last_purifier_configured = ext.configured;
  }

  if (mode_changed) {
    lv_obj_set_style_text_color(d.date_label, p.muted, 0);
  }

  d.last_mode = theme().mode;
}

}  // namespace ui
}  // namespace tablo
