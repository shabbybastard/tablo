#include "external_screen.h"

#include <cstdio>
#include <cstring>

#include "core/miio.h"
#include "core/platform.h"
#include "core/settings_validate.h"
#include "core/state_store.h"
#include "fonts/fonts.h"
#include "settings_tabs.h"
#include "theme.h"
#include "widgets.h"

namespace tablo {
namespace ui {
namespace {

const uint16_t kPurifierIntervals[] = {60, 300, 600, 1800, 3600};
constexpr int kPurifierIntervalCount =
    static_cast<int>(sizeof(kPurifierIntervals) /
                     sizeof(kPurifierIntervals[0]));

int purifier_interval_index(uint16_t seconds) {
  for (int i = 0; i < kPurifierIntervalCount; ++i) {
    if (kPurifierIntervals[i] == seconds) return i;
  }
  return 1;  // 5 min
}

void format_interval(uint16_t seconds, char* out, size_t out_size) {
  if (seconds >= 60U && seconds % 60U == 0U) {
    std::snprintf(out, out_size, "%u мин",
                  static_cast<unsigned>(seconds / 60U));
  } else {
    std::snprintf(out, out_size, "%u с", static_cast<unsigned>(seconds));
  }
}

lv_color_t service_color(bool enabled, bool configured, bool online,
                         bool valid) {
  if (!enabled) return palette().muted;
  if (!configured) return palette().red;
  if (online) return palette().green;
  return valid ? palette().amber : palette().red;
}

void set_url_summary(lv_obj_t* label, const char* url) {
  char safe[160] = {};
  redact_url_for_display(url, safe, sizeof(safe));
  set_label_text_safe(label, safe);
}

enum class EditField { Ip, Token };

struct TextEditModal {
  ExternalScreen* screen = nullptr;
  lv_obj_t* overlay = nullptr;
  lv_obj_t* textarea = nullptr;
  lv_obj_t* hint = nullptr;
  EditField field = EditField::Ip;
};

struct IntervalModal {
  ExternalScreen* screen = nullptr;
  lv_obj_t* overlay = nullptr;
  lv_obj_t* roller = nullptr;
  uint16_t current_s = 0;
  int custom_index = -1;
};

void make_primary_button(lv_obj_t* button) {
  lv_obj_add_style(button, &theme().button_primary, 0);
  lv_obj_add_style(button, &theme().button_primary_pressed, LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(button, 0, 0);
  remove_flags(button, LV_OBJ_FLAG_SCROLLABLE);
}

void make_ghost_button(lv_obj_t* button) {
  lv_obj_add_style(button, &theme().button_ghost, 0);
  lv_obj_add_style(button, &theme().button_ghost_pressed, LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(button, 0, 0);
  remove_flags(button, LV_OBJ_FLAG_SCROLLABLE);
}

void style_roller(lv_obj_t* roller) {
  lv_obj_add_style(roller, &theme().text18, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(roller, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_width(roller, 0, LV_PART_MAIN);
  lv_obj_set_style_pad_all(roller, 0, LV_PART_MAIN);
  lv_obj_add_style(roller, &theme().text18, LV_PART_SELECTED);
  lv_obj_add_style(roller, &theme().button_primary, LV_PART_SELECTED);
  lv_obj_set_style_pad_ver(roller, 6, LV_PART_SELECTED);
}

lv_obj_t* make_edit_row(lv_obj_t* parent, int32_t y, const char* caption,
                        lv_event_cb_t callback, ExternalScreen* screen,
                        lv_obj_t** summary) {
  lv_obj_t* button = lv_button_create(parent);
  lv_obj_remove_style_all(button);
  make_ghost_button(button);
  lv_obj_set_pos(button, 20, y);
  lv_obj_set_size(button, 416, 38);
  lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, screen);

  lv_obj_t* label = make_label(button, caption, &theme().text18);
  lv_obj_set_pos(label, 10, 7);
  lv_obj_set_size(label, 150, 26);

  *summary = make_label(button, "", &theme().muted14);
  lv_obj_set_pos(*summary, 150, 9);
  lv_obj_set_size(*summary, 236, 22);
  lv_obj_set_style_text_align(*summary, LV_TEXT_ALIGN_RIGHT, 0);
  lv_label_set_long_mode(*summary, LV_LABEL_LONG_MODE_DOTS);

  lv_obj_t* arrow = make_label(button, ">", &theme().accent14);
  lv_obj_set_pos(arrow, 386, 8);
  lv_obj_set_size(arrow, 20, 22);
  lv_obj_set_style_text_align(arrow, LV_TEXT_ALIGN_RIGHT, 0);
  return button;
}

void close_modal(TextEditModal* modal) {
  if (modal == nullptr) return;
  if (modal->screen != nullptr) {
    modal->screen->modal = nullptr;
  }
  if (modal->overlay != nullptr) {
    lv_obj_delete(modal->overlay);
  }
  delete modal;
}

void close_interval(IntervalModal* modal) {
  if (modal == nullptr) return;
  if (modal->screen != nullptr) {
    modal->screen->interval_modal = nullptr;
  }
  if (modal->overlay != nullptr) {
    lv_obj_delete(modal->overlay);
  }
  delete modal;
}

void modal_cancel_cb(lv_event_t* event) {
  close_modal(static_cast<TextEditModal*>(lv_event_get_user_data(event)));
}

void save_modal(TextEditModal* modal) {
  if (modal == nullptr || modal->textarea == nullptr ||
      modal->screen == nullptr) {
    return;
  }

  char text[40] = {};
  std::snprintf(text, sizeof(text), "%s",
                lv_textarea_get_text(modal->textarea));
  const ExternalInfo external = g_state.snapshot().external;

  if (modal->field == EditField::Ip) {
    if (text[0] != '\0' && !miio_valid_ipv4(text)) {
      lv_label_set_text(modal->hint, "Неверный IPv4, пример: 192.0.2.50");
      lv_obj_set_style_text_color(modal->hint, palette().red, 0);
      return;
    }
    close_modal(modal);
    platform().setExternalConfig(external.enabled, text, "");
    return;
  }

  if (text[0] == '\0') {
    if (external.token_set) {
      close_modal(modal);
      return;
    }
    lv_label_set_text(modal->hint, "Введите 32 hex-символа");
    lv_obj_set_style_text_color(modal->hint, palette().red, 0);
    return;
  }

  uint8_t token[kMiioTokenBytes] = {};
  if (!miio_parse_token(text, token)) {
    lv_label_set_text(modal->hint, "Нужно ровно 32 hex-символа");
    lv_obj_set_style_text_color(modal->hint, palette().red, 0);
    return;
  }

  close_modal(modal);
  platform().setExternalConfig(external.enabled, external.ip, text);
}

void modal_save_cb(lv_event_t* event) {
  save_modal(static_cast<TextEditModal*>(lv_event_get_user_data(event)));
}

void modal_clear_cb(lv_event_t* event) {
  close_modal(static_cast<TextEditModal*>(lv_event_get_user_data(event)));
  platform().clearSecret(SecretTarget::Purifier);
}

void open_modal(ExternalScreen& screen, EditField field) {
  if (screen.modal != nullptr) return;

  const ExternalInfo external = g_state.snapshot().external;
  auto* modal = new TextEditModal();
  modal->screen = &screen;
  modal->field = field;
  screen.modal = modal;

  modal->overlay = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(modal->overlay);
  lv_obj_set_pos(modal->overlay, 0, 0);
  lv_obj_set_size(modal->overlay, 480, 480);
  lv_obj_set_style_bg_color(modal->overlay, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(modal->overlay, LV_OPA_60, 0);
  remove_flags(modal->overlay, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(modal->overlay, LV_OBJ_FLAG_CLICKABLE);

  lv_obj_t* panel = make_card(modal->overlay, 10, 10, 460, 460);
  const bool is_ip = field == EditField::Ip;
  lv_obj_t* title = make_label(panel, is_ip ? "IP-адрес очистителя"
                                            : "Токен очистителя",
                               &theme().text28);
  lv_obj_set_pos(title, 18, 10);
  lv_obj_set_size(title, 424, 36);

  modal->hint = make_label(
      panel,
      is_ip ? "Например, 192.0.2.50"
            : (external.token_set ? "Пусто - оставить текущий токен"
                                  : "32 hex-символа; удобнее в /config"),
      &theme().muted14);
  lv_obj_set_pos(modal->hint, 18, 46);
  lv_obj_set_size(modal->hint, 424, 20);
  lv_label_set_long_mode(modal->hint, LV_LABEL_LONG_MODE_DOTS);

  modal->textarea = lv_textarea_create(panel);
  lv_obj_set_pos(modal->textarea, 18, 74);
  lv_obj_set_size(modal->textarea, 424, 48);
  lv_textarea_set_one_line(modal->textarea, true);
  lv_textarea_set_max_length(modal->textarea, is_ip ? 15 : 32);
  lv_textarea_set_accepted_chars(modal->textarea,
                                 is_ip ? "0123456789."
                                       : "0123456789abcdefABCDEF");
  lv_textarea_set_placeholder_text(
      modal->textarea, is_ip ? "192.0.2.50" : "32 hex-символа");
  if (!is_ip) {
    lv_textarea_set_password_mode(modal->textarea, true);
  }
  lv_obj_add_style(modal->textarea, &theme().text18, 0);
  if (is_ip && external.ip[0] != '\0') {
    lv_textarea_set_text(modal->textarea, external.ip);
  }

  lv_obj_t* keyboard = lv_keyboard_create(panel);
  lv_obj_set_align(keyboard, LV_ALIGN_DEFAULT);
  lv_obj_set_pos(keyboard, 10, 132);
  lv_obj_set_size(keyboard, 440, 260);
  lv_obj_set_style_text_font(keyboard, &lv_font_montserrat_14, 0);
  lv_keyboard_set_textarea(keyboard, modal->textarea);

  lv_obj_t* cancel = lv_button_create(panel);
  lv_obj_set_pos(cancel, 170, 404);
  lv_obj_set_size(cancel, 140, 42);
  make_ghost_button(cancel);
  lv_obj_add_event_cb(cancel, modal_cancel_cb, LV_EVENT_CLICKED, modal);
  lv_obj_t* cancel_label = make_label(cancel, "Отмена", &theme().text18);
  lv_obj_set_size(cancel_label, 130, 24);
  lv_obj_set_style_text_align(cancel_label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(cancel_label);

  lv_obj_t* save = lv_button_create(panel);
  lv_obj_set_pos(save, 322, 404);
  lv_obj_set_size(save, 120, 42);
  make_primary_button(save);
  lv_obj_add_event_cb(save, modal_save_cb, LV_EVENT_CLICKED, modal);
  lv_obj_t* save_label = make_label(save, "Сохранить", nullptr);
  lv_obj_set_style_text_font(save_label, &ui_font_18, 0);
  lv_obj_set_style_text_color(save_label, palette().dark_text, 0);
  lv_obj_set_size(save_label, 110, 24);
  lv_obj_set_style_text_align(save_label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(save_label);

  if (!is_ip && external.token_set) {
    lv_obj_t* clear = lv_button_create(panel);
    lv_obj_set_pos(clear, 18, 404);
    lv_obj_set_size(clear, 140, 42);
    make_ghost_button(clear);
    lv_obj_add_event_cb(clear, modal_clear_cb, LV_EVENT_CLICKED, modal);
    lv_obj_t* clear_label = make_label(clear, "Удалить", &theme().text18);
    lv_obj_set_size(clear_label, 130, 24);
    lv_obj_set_style_text_align(clear_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(clear_label);
  }
}

void ip_clicked_cb(lv_event_t* event) {
  auto* screen = static_cast<ExternalScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) open_modal(*screen, EditField::Ip);
}

void token_clicked_cb(lv_event_t* event) {
  auto* screen = static_cast<ExternalScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) open_modal(*screen, EditField::Token);
}

void interval_save_cb(lv_event_t* event) {
  auto* modal = static_cast<IntervalModal*>(lv_event_get_user_data(event));
  if (modal == nullptr || modal->roller == nullptr) return;
  const int index = lv_roller_get_selected(modal->roller);
  uint16_t interval =
      kPurifierIntervals[index >= 0 && index < kPurifierIntervalCount ? index
                                                                     : 1];
  if (modal->custom_index >= 0 && index == modal->custom_index) {
    interval = modal->current_s;
  }
  char buffer[16];
  format_interval(interval, buffer, sizeof(buffer));
  if (modal->screen != nullptr && modal->screen->interval_summary != nullptr) {
    set_label_text(modal->screen->interval_summary, buffer);
  }
  close_interval(modal);
  platform().setPurifierInterval(interval);
}

void interval_cancel_cb(lv_event_t* event) {
  close_interval(static_cast<IntervalModal*>(lv_event_get_user_data(event)));
}

void interval_clicked_cb(lv_event_t* event) {
  auto* screen = static_cast<ExternalScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) external_open_interval(*screen);
}

void enable_changed_cb(lv_event_t* event) {
  auto* screen = static_cast<ExternalScreen*>(lv_event_get_user_data(event));
  if (screen == nullptr || screen->enable_switch == nullptr ||
      screen->syncing_switch) {
    return;
  }
  const bool enabled =
      lv_obj_has_state(screen->enable_switch, LV_STATE_CHECKED);
  const ExternalInfo external = g_state.snapshot().external;

  if (enabled && (external.ip[0] == '\0' || !external.token_set)) {
    screen->syncing_switch = true;
    lv_obj_remove_state(screen->enable_switch, LV_STATE_CHECKED);
    screen->syncing_switch = false;
    set_label_text(screen->footer, "Сначала задайте IP и токен");
    return;
  }

  platform().setExternalConfig(enabled, external.ip, "");
  set_label_text(screen->footer, enabled ? "Опрос включён" : "Опрос выключен");
}

void check_clicked_cb(lv_event_t* event) {
  auto* screen = static_cast<ExternalScreen*>(lv_event_get_user_data(event));
  if (screen == nullptr) return;
  const ExternalInfo external = g_state.snapshot().external;
  if (!external.enabled || !external.configured) {
    set_label_text(screen->footer, "Сначала задайте IP и токен");
    return;
  }
  set_label_text(screen->footer, "Опрос очистителя...");
  platform().requestExternalRefresh();
}

}  // namespace

void external_list_create(ExternalListScreen& s, lv_event_cb_t version_cb,
                          lv_event_cb_t menu_cb, lv_event_cb_t open_cb) {
  lv_obj_t* scr = lv_obj_create(nullptr);
  lv_obj_remove_style_all(scr);
  lv_obj_add_style(scr, &theme().screen, 0);
  remove_flags(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_scrollbar_mode(scr, LV_SCROLLBAR_MODE_OFF);
  s.screen = scr;

  status_bar_create(s.status, scr, "←", menu_cb, version_cb);
  settings_tabs_create(scr, 3);

  lv_obj_t* title = make_label(scr, "Внешние сервисы", &theme().text28);
  lv_obj_set_pos(title, 14, 94);
  lv_obj_set_size(title, 452, 32);

  lv_obj_t* panel = make_card(scr, 12, 134, 456, 286);
  static const char* const kNames[kExternalServiceCount] = {
      "Очиститель Xiaomi", "Docker", "Transmission", "OpenCode"};
  for (size_t i = 0; i < kExternalServiceCount; ++i) {
    lv_obj_t* button = lv_button_create(panel);
    lv_obj_remove_style_all(button);
    make_ghost_button(button);
    lv_obj_set_pos(button, 16, 12 + static_cast<int32_t>(i) * 58);
    lv_obj_set_size(button, 424, 52);
    lv_obj_add_event_cb(
        button, open_cb, LV_EVENT_CLICKED,
        reinterpret_cast<void*>(static_cast<intptr_t>(i + 1)));

    s.rows[i].dot = make_dot(button, 12, 21, 10, palette().muted);

    lv_obj_t* name = make_label(button, kNames[i], &theme().text18);
    lv_obj_set_pos(name, 30, 4);
    lv_obj_set_size(name, 300, 24);

    s.rows[i].summary = make_label(button, "", &theme().muted14);
    lv_obj_set_pos(s.rows[i].summary, 30, 28);
    lv_obj_set_size(s.rows[i].summary, 330, 18);
    lv_obj_set_style_text_align(s.rows[i].summary, LV_TEXT_ALIGN_LEFT, 0);
    lv_label_set_long_mode(s.rows[i].summary, LV_LABEL_LONG_MODE_DOTS);

    lv_obj_t* arrow = make_label(button, ">", &theme().accent14);
    lv_obj_set_pos(arrow, 392, 13);
    lv_obj_set_size(arrow, 20, 22);
    lv_obj_set_style_text_align(arrow, LV_TEXT_ALIGN_RIGHT, 0);
  }
}

void external_list_update(ExternalListScreen& s, const AppState& state) {
  status_bar_update(s.status, state);

  const ExternalInfo& external = state.external;
  set_bg_color_if_changed(
      s.rows[0].dot,
      service_color(external.enabled, external.configured, external.online,
                    external.valid));
  if (!external.enabled) {
    set_label_text(s.rows[0].summary, "Выключено");
  } else if (!external.configured) {
    set_label_text(s.rows[0].summary, "Не настроено");
  } else if (external.ip[0] != '\0') {
    set_label_text_safe(s.rows[0].summary, external.ip);
  } else {
    set_label_text_safe(s.rows[0].summary, external.status);
  }

  const DockerInfo& docker = state.docker;
  set_bg_color_if_changed(
      s.rows[1].dot,
      service_color(docker.enabled, docker.configured, docker.online,
                    docker.valid));
  if (!docker.enabled) {
    set_label_text(s.rows[1].summary, "Выключено");
  } else if (!docker.configured) {
    set_label_text(s.rows[1].summary, "Не настроено");
  } else if (docker.url[0] != '\0') {
    set_url_summary(s.rows[1].summary, docker.url);
  } else {
    set_label_text_safe(s.rows[1].summary, docker.status);
  }

  const TransmissionInfo& tx = state.transmission;
  set_bg_color_if_changed(
      s.rows[2].dot,
      service_color(tx.enabled, tx.configured, tx.online, tx.valid));
  if (!tx.enabled) {
    set_label_text(s.rows[2].summary, "Выключено");
  } else if (!tx.configured) {
    set_label_text(s.rows[2].summary, "Не настроено");
  } else if (tx.url[0] != '\0') {
    set_url_summary(s.rows[2].summary, tx.url);
  } else {
    set_label_text_safe(s.rows[2].summary, tx.status);
  }

  const OpenCodeInfo& opencode = state.opencode;
  set_bg_color_if_changed(
      s.rows[3].dot,
      service_color(opencode.enabled, opencode.configured, opencode.online,
                    opencode.valid));
  if (!opencode.enabled) {
    set_label_text(s.rows[3].summary, "Выключено");
  } else if (!opencode.configured) {
    set_label_text(s.rows[3].summary, "Не настроено");
  } else if (opencode.url[0] != '\0') {
    set_url_summary(s.rows[3].summary, opencode.url);
  } else {
    set_label_text_safe(s.rows[3].summary, opencode.status);
  }
}

void external_screen_create(ExternalScreen& s, lv_event_cb_t version_cb,
                            lv_event_cb_t menu_cb) {
  lv_obj_t* scr = lv_obj_create(nullptr);
  lv_obj_remove_style_all(scr);
  lv_obj_add_style(scr, &theme().screen, 0);
  remove_flags(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_scrollbar_mode(scr, LV_SCROLLBAR_MODE_OFF);
  s.screen = scr;

  status_bar_create(s.status, scr, "←", menu_cb, version_cb);
  settings_tabs_create(scr, 3);

  lv_obj_t* title = make_label(scr, "Очиститель Xiaomi", &theme().text28);
  lv_obj_set_pos(title, 14, 94);
  lv_obj_set_size(title, 452, 32);

  lv_obj_t* panel = make_card(scr, 12, 134, 456, 286);

  lv_obj_t* enable_caption = make_label(panel, "Опрос очистителя",
                                        &theme().text18);
  lv_obj_set_pos(enable_caption, 20, 8);
  lv_obj_set_size(enable_caption, 300, 26);

  s.enable_switch = lv_switch_create(panel);
  lv_obj_set_pos(s.enable_switch, 390, 8);
  lv_obj_set_size(s.enable_switch, 46, 26);
  lv_obj_add_style(s.enable_switch, &theme().switch_track, LV_PART_MAIN);
  lv_obj_add_style(s.enable_switch, &theme().switch_indicator_off,
                   LV_PART_INDICATOR);
  lv_obj_add_style(
      s.enable_switch, &theme().switch_indicator_on,
      static_cast<lv_style_selector_t>(static_cast<uint32_t>(LV_PART_INDICATOR) |
                                       static_cast<uint32_t>(LV_STATE_CHECKED)));
  lv_obj_add_style(s.enable_switch, &theme().switch_knob, LV_PART_KNOB);
  lv_obj_add_event_cb(s.enable_switch, enable_changed_cb,
                      LV_EVENT_VALUE_CHANGED, &s);

  lv_obj_t* hint = make_label(panel, "Опрос по локальной сети",
                              &theme().muted14);
  lv_obj_set_pos(hint, 20, 34);
  lv_obj_set_size(hint, 416, 18);

  make_divider(panel, 20, 58, 416);

  make_edit_row(panel, 62, "IP-адрес", ip_clicked_cb, &s, &s.ip_summary);
  make_edit_row(panel, 106, "Токен", token_clicked_cb, &s, &s.token_summary);
  make_edit_row(panel, 150, "Интервал", interval_clicked_cb, &s,
                &s.interval_summary);

  make_divider(panel, 20, 194, 416);

  s.status_dot = make_dot(panel, 20, 204, 10, palette().muted);
  s.status_label = make_label(panel, "Не настроено", &theme().text14);
  lv_obj_set_pos(s.status_label, 38, 198);
  lv_obj_set_size(s.status_label, 398, 20);
  lv_label_set_long_mode(s.status_label, LV_LABEL_LONG_MODE_DOTS);

  s.model_label = make_label(panel, "Модель не определена", &theme().muted14);
  lv_obj_set_pos(s.model_label, 20, 216);
  lv_obj_set_size(s.model_label, 416, 18);
  lv_label_set_long_mode(s.model_label, LV_LABEL_LONG_MODE_DOTS);

  s.updated_label = make_label(panel, "Ещё не опрашивался", &theme().muted14);
  lv_obj_set_pos(s.updated_label, 20, 232);
  lv_obj_set_size(s.updated_label, 416, 16);
  lv_label_set_long_mode(s.updated_label, LV_LABEL_LONG_MODE_DOTS);

  s.check_button = lv_button_create(panel);
  lv_obj_set_pos(s.check_button, 20, 250);
  lv_obj_set_size(s.check_button, 200, 30);
  make_primary_button(s.check_button);
  lv_obj_add_event_cb(s.check_button, check_clicked_cb, LV_EVENT_CLICKED, &s);
  lv_obj_t* check_label = make_label(s.check_button, "Проверить сейчас",
                                      nullptr);
  lv_obj_set_style_text_font(check_label, &ui_font_14, 0);
  lv_obj_set_style_text_color(check_label, palette().dark_text, 0);
  lv_obj_set_size(check_label, 194, 22);
  lv_obj_set_style_text_align(check_label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(check_label);

  lv_obj_t* check_hint = make_label(panel, "Интервал меняется здесь",
                                     &theme().muted14);
  lv_obj_set_pos(check_hint, 230, 258);
  lv_obj_set_size(check_hint, 206, 18);
  lv_obj_set_style_text_align(check_hint, LV_TEXT_ALIGN_RIGHT, 0);
  lv_label_set_long_mode(check_hint, LV_LABEL_LONG_MODE_DOTS);

  s.footer = make_label(scr, "Настройки сохраняются автоматически",
                        &theme().muted14);
  lv_obj_set_pos(s.footer, 12, 430);
  lv_obj_set_size(s.footer, 456, 20);
  lv_obj_set_style_text_align(s.footer, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(s.footer, LV_LABEL_LONG_MODE_DOTS);
}

void external_screen_update(ExternalScreen& s, const AppState& state) {
  status_bar_update(s.status, state);
  const ExternalInfo& external = state.external;

  s.syncing_switch = true;
  if (external.enabled) {
    lv_obj_add_state(s.enable_switch, LV_STATE_CHECKED);
  } else {
    lv_obj_remove_state(s.enable_switch, LV_STATE_CHECKED);
  }
  s.syncing_switch = false;

  set_label_text_safe(s.ip_summary,
                      external.ip[0] != '\0' ? external.ip : "Не задан");
  set_label_text(s.token_summary,
                 external.token_set ? "Задан" : "Не задан");

  char buffer[64];
  format_interval(state.purifier_interval_s, buffer, sizeof(buffer));
  set_label_text(s.interval_summary, buffer);

  lv_color_t dot = palette().muted;
  if (!external.enabled) {
    dot = palette().muted;
  } else if (!external.configured) {
    dot = palette().red;
  } else if (external.online) {
    dot = palette().green;
  } else if (external.valid) {
    dot = palette().amber;
  } else {
    dot = palette().red;
  }
  set_bg_color_if_changed(s.status_dot, dot);

  if (external.status[0] != '\0') {
    set_label_text_safe(s.status_label, external.status);
  } else if (!external.enabled) {
    set_label_text(s.status_label, "Выключено");
  } else if (!external.configured) {
    set_label_text(s.status_label, "Не настроено");
  } else if (external.online) {
    set_label_text(s.status_label, "Подключено");
  } else {
    set_label_text(s.status_label, "Нет связи");
  }

  set_label_text_safe(s.model_label,
                      external.model[0] != '\0' ? external.model
                                                : "Модель не определена");

  if (external.valid) {
    uint32_t age = 0;
    if (state.uptime_s >= external.updated_uptime_s) {
      age = state.uptime_s - external.updated_uptime_s;
    }
    if (age < 60) {
      set_label_text(s.updated_label, "Обновлено только что");
    } else {
      std::snprintf(buffer, sizeof(buffer), "Обновлено %u мин назад",
                    static_cast<unsigned>(age / 60U));
      set_label_text(s.updated_label, buffer);
    }
  } else {
    set_label_text(s.updated_label, "Ещё не опрашивался");
  }

  if (external.enabled && external.configured) {
    lv_obj_remove_state(s.check_button, LV_STATE_DISABLED);
  } else {
    lv_obj_add_state(s.check_button, LV_STATE_DISABLED);
  }
}

void external_hide_modal(ExternalScreen& screen) {
  close_modal(static_cast<TextEditModal*>(screen.modal));
}

bool external_modal_visible(const ExternalScreen& screen) {
  return screen.modal != nullptr;
}

void external_modal_set_text(ExternalScreen& screen, const char* text) {
  auto* modal = static_cast<TextEditModal*>(screen.modal);
  if (modal != nullptr && modal->textarea != nullptr) {
    lv_textarea_set_text(modal->textarea, text != nullptr ? text : "");
  }
}

void external_modal_save(ExternalScreen& screen) {
  save_modal(static_cast<TextEditModal*>(screen.modal));
}

void external_edit_ip(ExternalScreen& screen) {
  open_modal(screen, EditField::Ip);
}

void external_edit_token(ExternalScreen& screen) {
  open_modal(screen, EditField::Token);
}

void external_open_interval(ExternalScreen& screen) {
  if (screen.interval_modal != nullptr) return;

  auto* modal = new IntervalModal();
  modal->screen = &screen;
  screen.interval_modal = modal;

  modal->overlay = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(modal->overlay);
  lv_obj_set_pos(modal->overlay, 0, 0);
  lv_obj_set_size(modal->overlay, 480, 480);
  lv_obj_set_style_bg_color(modal->overlay, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(modal->overlay, LV_OPA_60, 0);
  remove_flags(modal->overlay, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(modal->overlay, LV_OBJ_FLAG_CLICKABLE);

  lv_obj_t* panel = make_card(modal->overlay, 50, 70, 380, 340);
  lv_obj_t* title = make_label(panel, "Интервал опроса", &theme().text28);
  lv_obj_set_pos(title, 20, 12);
  lv_obj_set_size(title, 340, 40);

  lv_obj_t* hint = make_label(panel, "Как часто опрашивать очиститель",
                              &theme().muted14);
  lv_obj_set_pos(hint, 20, 50);
  lv_obj_set_size(hint, 340, 18);

  char options[160] = {};
  size_t used = 0;
  for (int i = 0; i < kPurifierIntervalCount; ++i) {
    char label[16];
    format_interval(kPurifierIntervals[i], label, sizeof(label));
    const int written = std::snprintf(
        options + used, sizeof(options) - used, i == 0 ? "%s" : "\n%s", label);
    if (written < 0 || static_cast<size_t>(written) >= sizeof(options) - used) {
      options[used] = '\0';
      break;
    }
    used += static_cast<size_t>(written);
  }
  const uint16_t current_s = g_state.snapshot().purifier_interval_s;
  modal->current_s = current_s;
  modal->custom_index = -1;
  bool is_preset = false;
  for (int i = 0; i < kPurifierIntervalCount; ++i) {
    if (kPurifierIntervals[i] == current_s) {
      is_preset = true;
      break;
    }
  }
  if (!is_preset) {
    char label[24];
    format_interval(current_s, label, sizeof(label));
    const int written = std::snprintf(options + used,
                                      sizeof(options) - used, "\n%s (сейчас)",
                                      label);
    if (written > 0 && static_cast<size_t>(written) < sizeof(options) - used) {
      modal->custom_index = kPurifierIntervalCount;
    }
  }

  modal->roller = lv_roller_create(panel);
  lv_obj_set_pos(modal->roller, 30, 84);
  lv_obj_set_size(modal->roller, 320, 132);
  lv_roller_set_options(modal->roller, options, LV_ROLLER_MODE_NORMAL);
  lv_roller_set_selected(
      modal->roller,
      static_cast<uint16_t>(modal->custom_index >= 0
                                ? modal->custom_index
                                : purifier_interval_index(current_s)),
      LV_ANIM_OFF);
  style_roller(modal->roller);
  lv_roller_set_visible_row_count(modal->roller, 3);

  lv_obj_t* cancel = lv_button_create(panel);
  lv_obj_set_pos(cancel, 30, 270);
  lv_obj_set_size(cancel, 150, 44);
  make_ghost_button(cancel);
  lv_obj_add_event_cb(cancel, interval_cancel_cb, LV_EVENT_CLICKED, modal);
  lv_obj_t* cancel_label = make_label(cancel, "Отмена", &theme().text18);
  lv_obj_set_size(cancel_label, 144, 24);
  lv_obj_set_style_text_align(cancel_label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(cancel_label);

  lv_obj_t* save = lv_button_create(panel);
  lv_obj_set_pos(save, 200, 270);
  lv_obj_set_size(save, 150, 44);
  make_primary_button(save);
  lv_obj_add_event_cb(save, interval_save_cb, LV_EVENT_CLICKED, modal);
  lv_obj_t* save_label = make_label(save, "Готово", nullptr);
  lv_obj_set_style_text_font(save_label, &ui_font_18, 0);
  lv_obj_set_style_text_color(save_label, palette().dark_text, 0);
  lv_obj_set_size(save_label, 144, 24);
  lv_obj_set_style_text_align(save_label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(save_label);
}

bool external_interval_visible(const ExternalScreen& screen) {
  return screen.interval_modal != nullptr;
}

void external_interval_select(ExternalScreen& screen, int index) {
  auto* modal = static_cast<IntervalModal*>(screen.interval_modal);
  if (modal == nullptr || modal->roller == nullptr) return;
  if (index < 0) index = 0;
  if (index >= kPurifierIntervalCount) index = kPurifierIntervalCount - 1;
  lv_roller_set_selected(modal->roller, static_cast<uint16_t>(index),
                         LV_ANIM_OFF);
}

void external_interval_save(ExternalScreen& screen) {
  auto* modal = static_cast<IntervalModal*>(screen.interval_modal);
  if (modal == nullptr || modal->roller == nullptr) return;
  const int index = lv_roller_get_selected(modal->roller);
  uint16_t interval =
      kPurifierIntervals[index >= 0 && index < kPurifierIntervalCount ? index
                                                                     : 1];
  if (modal->custom_index >= 0 && index == modal->custom_index) {
    interval = modal->current_s;
  }
  close_interval(modal);
  platform().setPurifierInterval(interval);
}

void external_interval_cancel(ExternalScreen& screen) {
  close_interval(static_cast<IntervalModal*>(screen.interval_modal));
}

}  // namespace ui
}  // namespace tablo
