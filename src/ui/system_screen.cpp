#include "system_screen.h"

#include <cstdio>

#include "core/platform.h"
#include "theme.h"
#include "ui_theme.h"
#include "widgets.h"

namespace tablo {
namespace ui {
namespace {
constexpr int32_t kSystemCardBottomPad = 16;

const char* wifi_quality(int8_t rssi) {
  if (rssi >= -55) return "Отлично";
  if (rssi >= -67) return "Хорошо";
  if (rssi >= -75) return "Средне";
  return "Слабо";
}

/** One "caption - value" line; the value shrinks with DOTS when it is long. */
lv_obj_t* make_info_row(lv_obj_t* parent, const char* caption,
                        lv_obj_t** value_out) {
  lv_obj_t* row = make_flex_row(parent, UI_GAP);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_START);
  lv_obj_set_width(row, LV_PCT(100));
  make_caption(row, caption);

  lv_obj_t* value = make_label(row, "-", nullptr);
  lv_obj_set_style_text_font(value, UI_FONT_BODY, 0);
  set_text_role(value, UiColorRole::Text);
  lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_set_width(value, 0);
  lv_obj_set_flex_grow(value, 1);
  lv_label_set_long_mode(value, LV_LABEL_LONG_MODE_DOTS);
  *value_out = value;
  return row;
}

void check_updates_cb(lv_event_t*) { platform().checkForUpdates(); }

void reboot_cb(lv_event_t*) { platform().reboot(); }

}  // namespace

void system_screen_create(SystemScreen& s, lv_event_cb_t version_cb,
                          lv_event_cb_t menu_cb) {
  lv_obj_t* scr = ui_screen();
  s.screen = scr;

  ui_header_tabs(s.status, scr, menu_cb, version_cb, 2);

  lv_obj_t* content = make_flex_column(scr, UI_GAP);
  lv_obj_set_width(content, LV_PCT(100));
  lv_obj_set_flex_grow(content, 1);

  lv_obj_t* card = ui_card(content);
  lv_obj_set_width(card, LV_PCT(100));
  lv_obj_set_flex_grow(card, 1);
  lv_obj_set_style_pad_row(card, UI_GAP, 0);
  lv_obj_set_style_pad_bottom(card, kSystemCardBottomPad, 0);

  ui_card_header(card, "СОСТОЯНИЕ", "ОФЛАЙН", &s.link_dot, &s.link_label);
  set_text_role(s.link_label, UiColorRole::Red);

  lv_obj_t* metrics = make_flex_row(card, UI_GAP);
  lv_obj_set_flex_align(metrics, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_START);
  lv_obj_set_width(metrics, LV_PCT(100));
  ui_metric_item(metrics, "CPU", "МГц", &s.cpu_value, 3);
  ui_metric_item(metrics, "RAM", "МБ", &s.ram_value, 5);
  ui_metric_item(metrics, "FLASH", "МБ", &s.flash_value, 4);

  lv_obj_t* rows = make_flex_column(card, UI_GAP);
  lv_obj_set_width(rows, LV_PCT(100));
  make_info_row(rows, "IP-АДРЕС", &s.ip_value);
  make_info_row(rows, "WI-FI", &s.wifi_value);
  make_info_row(rows, "АПТАЙМ", &s.uptime_value);

  lv_obj_t* actions = ui_btn_row(content);
  s.check_button = ui_button(actions, "Проверить обновления", true,
                             check_updates_cb, &s);
  s.reboot_button = ui_button(actions, "Перезагрузить", false, reboot_cb, &s);

  s.footer = make_label(content, "", nullptr);
  lv_obj_set_style_text_font(s.footer, UI_FONT_CAPTION, 0);
  set_text_role(s.footer, UiColorRole::MutedDim);
  lv_obj_set_style_text_align(s.footer, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_size(s.footer, LV_PCT(100), LV_SIZE_CONTENT);
  lv_label_set_long_mode(s.footer, LV_LABEL_LONG_MODE_WRAP);
}

void system_screen_update(SystemScreen& s, const AppState& state) {
  status_bar_update(s.status, state);
  if (s.reboot_button != nullptr) {
    if (state.ota.downloading) {
      lv_obj_add_state(s.reboot_button, LV_STATE_DISABLED);
    } else {
      lv_obj_remove_state(s.reboot_button, LV_STATE_DISABLED);
    }
  }

  const bool online = state.wifi_connected;
  set_label_text(s.link_label, online ? "ОНЛАЙН" : "ОФЛАЙН");
  const UiColorRole link_role =
      online ? UiColorRole::Green : UiColorRole::Red;
  set_text_role_if_changed(s.link_label, link_role);
  set_bg_role_if_changed(s.link_dot, link_role);

  char buffer[96];
  if (state.ip[0] != '\0') {
    std::snprintf(buffer, sizeof(buffer), "%s", state.ip);
  } else {
    std::snprintf(buffer, sizeof(buffer), "-");
  }
  set_label_text_safe(s.ip_value, buffer);

  if (state.wifi_connected) {
    std::snprintf(buffer, sizeof(buffer), "%s · %d дБм",
                  wifi_quality(state.wifi_rssi),
                  static_cast<int>(state.wifi_rssi));
  } else {
    std::snprintf(buffer, sizeof(buffer), "Нет");
  }
  set_label_text(s.wifi_value, buffer);

  if (state.cpu_mhz > 0) {
    std::snprintf(buffer, sizeof(buffer), "%u",
                  static_cast<unsigned>(state.cpu_mhz));
  } else {
    std::snprintf(buffer, sizeof(buffer), "-");
  }
  set_label_text(s.cpu_value, buffer);

  if (state.ram_free > 0) {
    std::snprintf(buffer, sizeof(buffer), "%.1f",
                  static_cast<double>(state.ram_free) / 1048576.0);
  } else {
    std::snprintf(buffer, sizeof(buffer), "-");
  }
  set_label_text(s.ram_value, buffer);

  if (state.flash_total > 0) {
    std::snprintf(buffer, sizeof(buffer), "%.1f",
                  static_cast<double>(state.flash_used) / 1048576.0);
  } else {
    std::snprintf(buffer, sizeof(buffer), "-");
  }
  set_label_text(s.flash_value, buffer);

  format_uptime(state.uptime_s, buffer, sizeof(buffer));
  set_label_text(s.uptime_value, buffer);

  if (state.ota.downloading) {
    std::snprintf(buffer, sizeof(buffer), "Загрузка обновления: %d%%",
                  static_cast<int>(state.ota.progress));
  } else if (state.ota.available && state.ota.version[0] != '\0') {
    std::snprintf(buffer, sizeof(buffer), "Доступно обновление %s",
                  state.ota.version);
  } else if (state.ota.status[0] != '\0') {
    std::snprintf(buffer, sizeof(buffer), "%s", state.ota.status);
  } else {
    std::snprintf(buffer, sizeof(buffer), "Данные обновляются автоматически");
  }
  set_label_text_safe(s.footer, buffer);
}

}  // namespace ui
}  // namespace tablo
