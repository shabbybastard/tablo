#include "external_screen.h"

#include <cstdio>
#include <cstring>

#include "core/miio.h"
#include "core/platform.h"
#include "core/settings_validate.h"
#include "core/state_store.h"
#include "theme.h"
#include "ui_theme.h"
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

UiColorRole service_color(bool enabled, bool configured, bool online,
                         bool valid) {
  if (!enabled) return UiColorRole::Muted;
  if (!configured) return UiColorRole::Red;
  if (online) return UiColorRole::Green;
  return valid ? UiColorRole::Amber : UiColorRole::Red;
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

/* ------------------------------------------------------------- dialogs */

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
      set_label_text(modal->hint, "Неверный IPv4, пример: 192.0.2.50");
      set_text_role(modal->hint, UiColorRole::Red);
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
    set_label_text(modal->hint, "Введите 32 hex-символа");
    set_text_role(modal->hint, UiColorRole::Red);
    return;
  }

  uint8_t token[kMiioTokenBytes] = {};
  if (!miio_parse_token(text, token)) {
    set_label_text(modal->hint, "Нужно ровно 32 hex-символа");
    set_text_role(modal->hint, UiColorRole::Red);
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

  const bool is_ip = field == EditField::Ip;
  const char* hint =
      is_ip ? "Например, 192.0.2.50"
            : (external.token_set ? "Пусто - оставить текущий токен"
                                  : "32 hex-символа; удобнее в /config");
  UiTextModalOptions options;
  options.title = is_ip ? "IP-адрес очистителя" : "Токен очистителя";
  options.hint = hint;
  options.placeholder = is_ip ? "192.0.2.50" : "32 hex-символа";
  options.initial_text = is_ip ? external.ip : "";
  options.max_length = is_ip ? 15 : 32;
  options.accepted_chars = is_ip ? "0123456789."
                                 : "0123456789abcdefABCDEF";
  options.password = !is_ip;
  UiTextModalWidgets widgets = ui_text_modal(options);
  modal->overlay = widgets.overlay;
  modal->hint = widgets.hint;
  modal->textarea = widgets.textarea;

  if (!is_ip && external.token_set) {
    ui_button(widgets.actions, "Удалить", false, modal_clear_cb, modal);
  }
  ui_button(widgets.actions, "Отмена", false, modal_cancel_cb, modal);
  ui_button(widgets.actions, "Сохранить", true, modal_save_cb, modal);
}

void ip_clicked_cb(lv_event_t* event) {
  auto* screen = static_cast<ExternalScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) open_modal(*screen, EditField::Ip);
}

void token_clicked_cb(lv_event_t* event) {
  auto* screen = static_cast<ExternalScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) open_modal(*screen, EditField::Token);
}

void save_interval(IntervalModal* modal) {
  if (modal == nullptr || modal->roller == nullptr) return;
  const int index = lv_roller_get_selected(modal->roller);
  uint16_t interval =
      kPurifierIntervals[index >= 0 && index < kPurifierIntervalCount ? index
                                                                     : 1];
  if (modal->custom_index >= 0 && index == modal->custom_index) {
    interval = modal->current_s;
  }
  ExternalScreen* screen = modal->screen;
  if (screen != nullptr && screen->interval_summary != nullptr) {
    char buffer[16];
    format_interval(interval, buffer, sizeof(buffer));
    set_label_text(screen->interval_summary, buffer);
  }
  close_interval(modal);
  platform().setPurifierInterval(interval);
}

void interval_save_cb(lv_event_t* event) {
  save_interval(static_cast<IntervalModal*>(lv_event_get_user_data(event)));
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

/* ------------------------------------------------------- list of services */

}  // namespace

void external_list_create(ExternalListScreen& s, lv_event_cb_t version_cb,
                          lv_event_cb_t menu_cb, lv_event_cb_t open_cb) {
  lv_obj_t* scr = ui_screen();
  s.screen = scr;

  ui_header_tabs(s.status, scr, menu_cb, version_cb, 3);

  lv_obj_t* content = make_flex_column(scr, UI_GAP);
  lv_obj_set_width(content, LV_PCT(100));
  lv_obj_set_flex_grow(content, 1);

  lv_obj_t* panel = ui_card(content);
  lv_obj_set_width(panel, LV_PCT(100));
  lv_obj_set_flex_grow(panel, 1);
  lv_obj_set_style_pad_row(panel, UI_GAP_INLINE, 0);

  make_caption(panel, "ЛОКАЛЬНЫЕ СЕРВИСЫ");

  static const char* const kNames[kExternalServiceCount] = {
      "Очиститель Xiaomi", "Docker", "Transmission", "OpenCode"};
  for (size_t i = 0; i < kExternalServiceCount; ++i) {
    ui_list_row(panel, kNames[i], "", open_cb,
                reinterpret_cast<void*>(static_cast<intptr_t>(i + 1)), nullptr,
                &s.rows[i].summary, &s.rows[i].dot);
  }
  ui_spacer(panel);
}

void external_list_update(ExternalListScreen& s, const AppState& state) {
  status_bar_update(s.status, state);

  const ExternalInfo& external = state.external;
  set_bg_role_if_changed(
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
  set_bg_role_if_changed(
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
  set_bg_role_if_changed(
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
  set_bg_role_if_changed(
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
  (void)version_cb;
  lv_obj_t* scr = ui_screen();
  s.screen = scr;

  ui_header_sub(scr, "Очиститель Xiaomi", menu_cb);

  lv_obj_t* content = make_flex_column(scr, UI_GAP);
  lv_obj_set_width(content, LV_PCT(100));
  lv_obj_set_flex_grow(content, 1);

  lv_obj_t* panel = ui_card(content);
  lv_obj_set_width(panel, LV_PCT(100));
  lv_obj_set_flex_grow(panel, 1);
  lv_obj_set_style_pad_row(panel, UI_GAP_INLINE, 0);

  ui_card_header(panel, "ПОДКЛЮЧЕНИЕ", "Не настроено", &s.status_dot,
                 &s.status_label);

  ui_toggle_row(panel, "Опрос очистителя", &s.enable_switch,
                enable_changed_cb, &s, "Опрос по локальной сети");

  ui_list_row(panel, "IP-адрес", nullptr, ip_clicked_cb, &s, &s.ip_summary);
  ui_list_row(panel, "Токен", nullptr, token_clicked_cb, &s,
              &s.token_summary);
  ui_list_row(panel, "Интервал", nullptr, interval_clicked_cb, &s,
              &s.interval_summary);

  ui_spacer(panel);

  lv_obj_t* actions = ui_btn_row(panel);
  s.check_button = ui_button(actions, "Проверить сейчас", true,
                             check_clicked_cb, &s, false);
  lv_obj_set_width(s.check_button, LV_PCT(UI_HALF_BTN_PCT));
  s.updated_label = ui_text_line(actions, "Ещё не опрашивался",
                                    UI_FONT_CAPTION, UiColorRole::Muted, true);
  lv_obj_set_style_text_align(s.updated_label, LV_TEXT_ALIGN_RIGHT, 0);

  s.footer = ui_text_line(scr, "Настройки сохраняются автоматически",
                             UI_FONT_CAPTION, UiColorRole::Muted, false);
  lv_obj_set_size(s.footer, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_style_text_align(s.footer, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(s.footer, LV_LABEL_LONG_MODE_WRAP);
}

void external_screen_update(ExternalScreen& s, const AppState& state) {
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
  set_label_text(s.token_summary, external.token_set ? "Задан" : "Не задан");

  char buffer[64];
  format_interval(state.purifier_interval_s, buffer, sizeof(buffer));
  set_label_text(s.interval_summary, buffer);

  UiColorRole status_color = UiColorRole::Muted;
  if (!external.enabled) {
    status_color = UiColorRole::Muted;
  } else if (!external.configured) {
    status_color = UiColorRole::Red;
  } else if (external.online) {
    status_color = UiColorRole::Green;
  } else if (external.valid) {
    status_color = UiColorRole::Amber;
  } else {
    status_color = UiColorRole::Red;
  }
  set_bg_role_if_changed(s.status_dot, status_color);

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
  set_text_role_if_changed(s.status_label, status_color);

  /* Freshness, per UI_STYLEGUIDE.md: stay quiet while the data is recent and
   * surface the age only when it is older than three minutes. */
  char fresh[32] = {};
  if (external.valid && format_freshness(state.uptime_s,
                                         external.updated_uptime_s, fresh,
                                         sizeof(fresh))) {
    std::snprintf(buffer, sizeof(buffer), "Обновлено %s", fresh);
    set_label_text(s.updated_label, buffer);
    set_text_role_if_changed(s.updated_label, UiColorRole::Amber);
  } else if (external.valid) {
    set_label_text(s.updated_label, "");
    set_text_role_if_changed(s.updated_label, UiColorRole::Muted);
  } else {
    set_label_text(s.updated_label, "Ещё не опрашивался");
    set_text_role_if_changed(s.updated_label, UiColorRole::Muted);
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

void external_close_modals(ExternalScreen& screen) {
  close_modal(static_cast<TextEditModal*>(screen.modal));
  close_interval(static_cast<IntervalModal*>(screen.interval_modal));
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

  UiModal base = ui_modal_open(false, false);
  modal->overlay = base.overlay;
  lv_obj_t* panel = base.panel;
  ui_modal_title(panel, "Интервал опроса");
  ui_modal_hint(panel, "Как часто опрашивать очиститель");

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
    const int written = std::snprintf(options + used, sizeof(options) - used,
                                      "\n%s (сейчас)", label);
    if (written > 0 && static_cast<size_t>(written) < sizeof(options) - used) {
      modal->custom_index = kPurifierIntervalCount;
    }
  }

  modal->roller = ui_roller(
      panel, options,
      static_cast<uint16_t>(modal->custom_index >= 0
                                ? modal->custom_index
                                : purifier_interval_index(current_s)),
      3);

  lv_obj_t* actions = ui_btn_row(panel);
  ui_button(actions, "Отмена", false, interval_cancel_cb, modal);
  ui_button(actions, "Готово", true, interval_save_cb, modal);
}

bool external_interval_visible(const ExternalScreen& screen) {
  return screen.interval_modal != nullptr;
}

void external_interval_select(ExternalScreen& screen, int index) {
  auto* modal = static_cast<IntervalModal*>(screen.interval_modal);
  if (modal == nullptr || modal->roller == nullptr) return;
  const int total =
      kPurifierIntervalCount + (modal->custom_index >= 0 ? 1 : 0);
  if (index < 0) index = 0;
  if (index >= total) index = total - 1;
  lv_roller_set_selected(modal->roller, static_cast<uint16_t>(index),
                         LV_ANIM_OFF);
}

void external_interval_save(ExternalScreen& screen) {
  save_interval(static_cast<IntervalModal*>(screen.interval_modal));
}

void external_interval_cancel(ExternalScreen& screen) {
  close_interval(static_cast<IntervalModal*>(screen.interval_modal));
}

}  // namespace ui
}  // namespace tablo
