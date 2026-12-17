#include "service_screen.h"

#include <cstdio>
#include <cstring>

#include "core/platform.h"
#include "core/settings_validate.h"
#include "core/state_store.h"
#include "status_bar.h"
#include "theme.h"
#include "ui_theme.h"
#include "widgets.h"

namespace tablo {
namespace ui {
namespace {

const uint16_t kDockerIntervals[] = {30, 60, 300, 600, 1800, 3600};
const uint16_t kTransmissionIntervals[] = {10, 15, 30, 60, 300, 600};
const uint16_t kOpenCodeIntervals[] = {30, 60, 300, 600, 1800, 3600};

/** Scrollable nested list: radius 8, elevated background, flex column. */
lv_obj_t* make_list_block(lv_obj_t* parent) {
  lv_obj_t* block = lv_obj_create(parent);
  lv_obj_remove_style_all(block);
  lv_obj_add_flag(block, LV_OBJ_FLAG_EVENT_BUBBLE);
  set_bg_role(block, UiColorRole::PanelAlt);
  lv_obj_set_style_bg_opa(block, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(block, UI_RADIUS_INNER, 0);
  lv_obj_set_style_pad_all(block, UI_INNER_PAD, 0);
  lv_obj_set_style_pad_row(block, UI_GAP_INLINE, 0);
  lv_obj_set_layout(block, LV_LAYOUT_FLEX);
  lv_obj_set_flex_flow(block, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(block, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_START);
  lv_obj_set_width(block, LV_PCT(100));
  lv_obj_set_flex_grow(block, 1);
  lv_obj_add_flag(block, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(block, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(block, LV_SCROLLBAR_MODE_AUTO);
  return block;
}

const char* kind_title(ServiceKind kind) {
  switch (kind) {
    case ServiceKind::Docker:
      return "Docker";
    case ServiceKind::Transmission:
      return "Transmission";
    case ServiceKind::OpenCode:
      return "OpenCode";
  }
  return "Сервис";
}

const char* kind_secret_caption(ServiceKind kind) {
  return kind == ServiceKind::Transmission ? "Пароль" : "Токен";
}

const char* kind_hint(ServiceKind kind) {
  switch (kind) {
    case ServiceKind::Docker:
      return "Docker Engine API";
    case ServiceKind::Transmission:
      return "Transmission RPC";
    case ServiceKind::OpenCode:
      return "Статус OpenCode";
  }
  return "Внешний сервис";
}

const char* kind_url_placeholder(ServiceKind kind) {
  switch (kind) {
    case ServiceKind::Docker:
      return "http://192.0.2.10:2375";
    case ServiceKind::Transmission:
      return "http://192.0.2.11:9091/transmission/rpc";
    case ServiceKind::OpenCode:
      return "http://192.0.2.13:8099/status";
  }
  return "http://192.0.2.10";
}

const uint16_t* intervals_for(ServiceKind kind, int& count) {
  switch (kind) {
    case ServiceKind::Docker:
      count = static_cast<int>(sizeof(kDockerIntervals) /
                               sizeof(kDockerIntervals[0]));
      return kDockerIntervals;
    case ServiceKind::Transmission:
      count = static_cast<int>(sizeof(kTransmissionIntervals) /
                               sizeof(kTransmissionIntervals[0]));
      return kTransmissionIntervals;
    case ServiceKind::OpenCode:
      count = static_cast<int>(sizeof(kOpenCodeIntervals) /
                               sizeof(kOpenCodeIntervals[0]));
      return kOpenCodeIntervals;
  }
  count = 0;
  return nullptr;
}

int interval_index(ServiceKind kind, uint16_t seconds) {
  int count = 0;
  const uint16_t* values = intervals_for(kind, count);
  for (int i = 0; i < count; ++i) {
    if (values[i] == seconds) return i;
  }
  return 0;
}

void format_interval(uint16_t seconds, char* out, size_t out_size) {
  if (seconds >= 60U && seconds % 60U == 0U) {
    std::snprintf(out, out_size, "%u мин",
                  static_cast<unsigned>(seconds / 60U));
  } else {
    std::snprintf(out, out_size, "%u с", static_cast<unsigned>(seconds));
  }
}

bool valid_url(const char* url) { return settings_valid_url(url); }

UiColorRole service_color(bool enabled, bool configured, bool online,
                         bool valid) {
  if (!enabled) return UiColorRole::Muted;
  if (!configured) return UiColorRole::Red;
  if (online) return UiColorRole::Green;
  return valid ? UiColorRole::Amber : UiColorRole::Red;
}

UiColorRole container_state_color(const char* state) {
  if (state == nullptr || state[0] == '\0') return UiColorRole::Muted;
  if (std::strcmp(state, "up") == 0) return UiColorRole::Green;
  if (std::strcmp(state, "paused") == 0) return UiColorRole::Amber;
  return UiColorRole::Red;
}

struct ServiceView {
  bool enabled = false;
  bool configured = false;
  bool valid = false;
  bool online = false;
  bool secret_set = false;
  const char* url = "";
  const char* user = "";
  const char* status = "";
  uint16_t interval_s = 60;
  uint32_t updated_uptime_s = 0;
};

ServiceView view_for(ServiceKind kind, const AppState& state) {
  ServiceView view{};
  switch (kind) {
    case ServiceKind::Docker: {
      const DockerInfo& info = state.docker;
      view.enabled = info.enabled;
      view.configured = info.configured;
      view.valid = info.valid;
      view.online = info.online;
      view.secret_set = info.token_set;
      view.url = info.url;
      view.status = info.status;
      view.interval_s = info.interval_s;
      view.updated_uptime_s = info.updated_uptime_s;
      break;
    }
    case ServiceKind::Transmission: {
      const TransmissionInfo& info = state.transmission;
      view.enabled = info.enabled;
      view.configured = info.configured;
      view.valid = info.valid;
      view.online = info.online;
      view.secret_set = info.password_set;
      view.url = info.url;
      view.user = info.user;
      view.status = info.status;
      view.interval_s = info.interval_s;
      view.updated_uptime_s = info.updated_uptime_s;
      break;
    }
    case ServiceKind::OpenCode: {
      const OpenCodeInfo& info = state.opencode;
      view.enabled = info.enabled;
      view.configured = info.configured;
      view.valid = info.valid;
      view.online = info.online;
      view.secret_set = info.token_set;
      view.url = info.url;
      view.status = info.status;
      view.interval_s = info.interval_s;
      view.updated_uptime_s = info.updated_uptime_s;
      break;
    }
  }
  return view;
}

void apply_config(ServiceScreen& screen, const char* url, const char* user,
                  const char* secret, bool enabled, uint16_t interval_s) {
  const char* safe_url = url != nullptr ? url : "";
  const char* safe_user = user != nullptr ? user : "";
  const char* safe_secret = secret != nullptr ? secret : "";
  switch (screen.kind) {
    case ServiceKind::Docker:
      platform().setDockerConfig(enabled, safe_url, safe_secret, interval_s);
      break;
    case ServiceKind::Transmission:
      platform().setTransmissionConfig(enabled, safe_url, safe_user,
                                       safe_secret, interval_s);
      break;
    case ServiceKind::OpenCode:
      platform().setOpenCodeConfig(enabled, safe_url, safe_secret,
                                     interval_s);
      break;
  }
}

struct EditModal {
  ServiceScreen* screen = nullptr;
  lv_obj_t* overlay = nullptr;
  lv_obj_t* textarea = nullptr;
  lv_obj_t* hint = nullptr;
  int field = 0;
};

struct IntervalModal {
  ServiceScreen* screen = nullptr;
  lv_obj_t* overlay = nullptr;
  lv_obj_t* roller = nullptr;
  uint16_t current_s = 0;
  int custom_index = -1;
};

struct ContainerModal;
struct ContainerRowContext {
  ContainerModal* modal = nullptr;
  lv_obj_t* checkbox = nullptr;
};

struct ContainerModal {
  ServiceScreen* screen = nullptr;
  lv_obj_t* overlay = nullptr;
  lv_obj_t* hint = nullptr;
  lv_obj_t* list = nullptr;
  lv_obj_t* checkboxes[kMaxDockerAvailable] = {};
  ContainerRowContext row_contexts[kMaxDockerAvailable] = {};
  char names[kMaxDockerAvailable][32] = {};
  int count = 0;
  uint32_t list_hash = 0;
};

uint32_t container_list_hash(const DockerInfo& docker);
void fill_container_list(ContainerModal& modal, const DockerInfo& docker);

void close_edit(EditModal* modal) {
  if (modal == nullptr) return;
  if (modal->screen != nullptr) modal->screen->edit_modal = nullptr;
  if (modal->overlay != nullptr) lv_obj_delete(modal->overlay);
  delete modal;
}

void close_interval(IntervalModal* modal) {
  if (modal == nullptr) return;
  if (modal->screen != nullptr) modal->screen->interval_modal = nullptr;
  if (modal->overlay != nullptr) lv_obj_delete(modal->overlay);
  delete modal;
}

void close_containers(ContainerModal* modal) {
  if (modal == nullptr) return;
  if (modal->screen != nullptr) modal->screen->container_modal = nullptr;
  if (modal->overlay != nullptr) lv_obj_delete(modal->overlay);
  delete modal;
}

void edit_cancel_cb(lv_event_t* event) {
  close_edit(static_cast<EditModal*>(lv_event_get_user_data(event)));
}

void save_edit(EditModal* modal) {
  if (modal == nullptr || modal->textarea == nullptr ||
      modal->screen == nullptr) {
    return;
  }

  char text[128] = {};
  std::snprintf(text, sizeof(text), "%s",
                lv_textarea_get_text(modal->textarea));
  const AppState state = g_state.snapshot();
  ServiceScreen* screen = modal->screen;
  const ServiceView view = view_for(screen->kind, state);

  if (modal->field == 0) {
    if (text[0] == '\0') {
      /* Empty field keeps the current URL; the masked display URL is never
       * copied into the editable textarea. */
      if (view.url[0] != '\0') {
        close_edit(modal);
        return;
      }
      if (view.enabled) {
        set_label_text(modal->hint, "Введите URL сервиса");
        set_text_role(modal->hint, UiColorRole::Red);
        return;
      }
    } else if (!valid_url(text)) {
      set_label_text(modal->hint, "URL: http:// или https://");
      set_text_role(modal->hint, UiColorRole::Red);
      return;
    }
    close_edit(modal);
    apply_config(*screen, text, view.user, "", view.enabled,
                 view.interval_s);
    return;
  }

  if (modal->field == 1) {
    close_edit(modal);
    apply_config(*screen, view.url, text, "", view.enabled,
                 view.interval_s);
    return;
  }

  if (text[0] == '\0') {
    close_edit(modal);
    return;
  }
  close_edit(modal);
  apply_config(*screen, view.url, view.user, text, view.enabled,
               view.interval_s);
}

void edit_save_cb(lv_event_t* event) {
  save_edit(static_cast<EditModal*>(lv_event_get_user_data(event)));
}

void edit_clear_cb(lv_event_t* event) {
  auto* modal = static_cast<EditModal*>(lv_event_get_user_data(event));
  if (modal == nullptr || modal->screen == nullptr) return;
  SecretTarget target = SecretTarget::Docker;
  switch (modal->screen->kind) {
    case ServiceKind::Docker:
      target = SecretTarget::Docker;
      break;
    case ServiceKind::Transmission:
      target = SecretTarget::Transmission;
      break;
    case ServiceKind::OpenCode:
      target = SecretTarget::OpenCode;
      break;
  }
  close_edit(modal);
  platform().clearSecret(target);
}

void open_edit(ServiceScreen& screen, int field) {
  if (screen.edit_modal != nullptr) return;

  const AppState state = g_state.snapshot();
  const ServiceView view = view_for(screen.kind, state);
  auto* modal = new EditModal();
  modal->screen = &screen;
  modal->field = field;
  screen.edit_modal = modal;

  const bool is_url = field == 0;
  const bool is_user = field == 1;
  char title_text[64];
  if (is_url) {
    std::snprintf(title_text, sizeof(title_text), "%s: URL",
                  kind_title(screen.kind));
  } else if (is_user) {
    std::snprintf(title_text, sizeof(title_text), "%s: логин",
                  kind_title(screen.kind));
  } else {
    std::snprintf(title_text, sizeof(title_text), "%s: %s",
                  kind_title(screen.kind), kind_secret_caption(screen.kind));
  }

  const char* hint_text =
      is_url ? (view.url[0] != '\0'
                    ? "Пусто - оставить текущий URL"
                    : kind_url_placeholder(screen.kind))
             : (is_user ? "Необязательно"
                        : (view.secret_set ? "Пусто - оставить текущий"
                                           : "Секрет не задан"));

  UiTextModalOptions options;
  options.title = title_text;
  options.hint = hint_text;
  options.placeholder =
      is_url ? kind_url_placeholder(screen.kind)
             : (is_user ? "Логин" : kind_secret_caption(screen.kind));
  options.max_length = is_url ? 127 : (is_user ? 31 : 63);
  options.password = !is_url && !is_user;
  if (is_user && view.user[0] != '\0') {
    options.initial_text = view.user;
  }
  UiTextModalWidgets widgets = ui_text_modal(options);
  modal->overlay = widgets.overlay;
  modal->hint = widgets.hint;
  modal->textarea = widgets.textarea;

  if (!is_url && !is_user && view.secret_set) {
    ui_button(widgets.actions, "Удалить", false, edit_clear_cb, modal);
  }
  ui_button(widgets.actions, "Отмена", false, edit_cancel_cb, modal);
  ui_button(widgets.actions, "Сохранить", true, edit_save_cb, modal);
}

void url_clicked_cb(lv_event_t* event) {
  auto* screen = static_cast<ServiceScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) open_edit(*screen, 0);
}

void user_clicked_cb(lv_event_t* event) {
  auto* screen = static_cast<ServiceScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) open_edit(*screen, 1);
}

void secret_clicked_cb(lv_event_t* event) {
  auto* screen = static_cast<ServiceScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) open_edit(*screen, 2);
}

void interval_save(ServiceScreen& screen, int index, uint16_t custom_s = 0,
                   bool use_custom = false) {
  const AppState state = g_state.snapshot();
  const ServiceView view = view_for(screen.kind, state);
  int count = 0;
  const uint16_t* values = intervals_for(screen.kind, count);
  if (values == nullptr || count == 0) return;
  if (index < 0) index = 0;
  if (index >= count) index = count - 1;
  apply_config(screen, view.url, view.user, "", view.enabled,
               use_custom ? custom_s : values[index]);
}

void interval_save_cb(lv_event_t* event) {
  auto* modal = static_cast<IntervalModal*>(lv_event_get_user_data(event));
  if (modal == nullptr || modal->screen == nullptr ||
      modal->roller == nullptr) {
    return;
  }
  const int index = lv_roller_get_selected(modal->roller);
  ServiceScreen* screen = modal->screen;
  const uint16_t custom_s = modal->current_s;
  const bool use_custom =
      modal->custom_index >= 0 && index == modal->custom_index;
  close_interval(modal);
  interval_save(*screen, index, custom_s, use_custom);
}

void interval_cancel_cb(lv_event_t* event) {
  close_interval(static_cast<IntervalModal*>(lv_event_get_user_data(event)));
}

void interval_clicked_cb(lv_event_t* event) {
  auto* screen = static_cast<ServiceScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) service_open_interval(*screen);
}

void containers_clicked_cb(lv_event_t* event) {
  auto* screen = static_cast<ServiceScreen*>(lv_event_get_user_data(event));
  if (screen != nullptr) service_open_containers(*screen);
}

void enable_changed_cb(lv_event_t* event) {
  auto* screen = static_cast<ServiceScreen*>(lv_event_get_user_data(event));
  if (screen == nullptr || screen->enable_switch == nullptr ||
      screen->syncing_switch) {
    return;
  }
  const bool enabled =
      lv_obj_has_state(screen->enable_switch, LV_STATE_CHECKED);
  const AppState state = g_state.snapshot();
  const ServiceView view = view_for(screen->kind, state);
  if (enabled && !valid_url(view.url)) {
    screen->syncing_switch = true;
    lv_obj_remove_state(screen->enable_switch, LV_STATE_CHECKED);
    screen->syncing_switch = false;
    set_label_text(screen->footer, "Сначала задайте URL сервиса");
    return;
  }
  apply_config(*screen, view.url, view.user, "", enabled,
               view.interval_s);
  set_label_text(screen->footer, enabled ? "Опрос включён" : "Опрос выключен");
}

void check_clicked_cb(lv_event_t* event) {
  auto* screen = static_cast<ServiceScreen*>(lv_event_get_user_data(event));
  if (screen == nullptr) return;
  const AppState state = g_state.snapshot();
  const ServiceView view = view_for(screen->kind, state);
  if (!view.enabled || !view.configured) {
    set_label_text(screen->footer, "Сначала задайте URL сервиса");
    return;
  }
  set_label_text(screen->footer, "Опрос сервиса...");
  switch (screen->kind) {
    case ServiceKind::Docker:
      platform().requestDockerRefresh();
      break;
    case ServiceKind::Transmission:
      platform().requestTransmissionRefresh();
      break;
    case ServiceKind::OpenCode:
      platform().requestOpenCodeRefresh();
      break;
  }
}

}  // namespace

void service_screen_create(ServiceScreen& s, ServiceKind kind,
                           lv_event_cb_t version_cb, lv_event_cb_t menu_cb) {
  (void)version_cb;
  s.kind = kind;

  lv_obj_t* scr = ui_screen();
  /* Keep a positive spacer above the actions even with a 2-line footer. */
  lv_obj_set_style_pad_row(scr, UI_INNER_PAD, 0);
  s.screen = scr;

  ui_header_sub(scr, kind_title(kind), menu_cb);

  lv_obj_t* content = make_flex_column(scr, UI_GAP);
  lv_obj_set_width(content, LV_PCT(100));
  lv_obj_set_flex_grow(content, 1);

  lv_obj_t* panel = ui_card(content);
  lv_obj_set_width(panel, LV_PCT(100));
  lv_obj_set_flex_grow(panel, 1);
  lv_obj_set_style_pad_row(panel, UI_GAP_INLINE, 0);

  ui_card_header(panel, "ПОДКЛЮЧЕНИЕ", "Не настроено", &s.status_dot,
                 &s.status_label);

  ui_toggle_row(panel, "Опрос сервиса", &s.enable_switch, enable_changed_cb,
                &s, kind_hint(kind));

  ui_list_row(panel, "URL", nullptr, url_clicked_cb, &s, &s.url_summary);

  if (kind == ServiceKind::Transmission) {
    ui_list_row(panel, "Логин", nullptr, user_clicked_cb, &s,
                &s.user_summary);
    ui_list_row(panel, "Пароль", nullptr, secret_clicked_cb, &s,
                &s.secret_summary);
    ui_list_row(panel, "Интервал", nullptr, interval_clicked_cb, &s,
                &s.interval_summary);
  } else if (kind == ServiceKind::Docker) {
    ui_list_row(panel, "Токен", nullptr, secret_clicked_cb, &s,
                &s.secret_summary);
    ui_list_row(panel, "Интервал", nullptr, interval_clicked_cb, &s,
                &s.interval_summary);
    ui_list_row(panel, "Контейнеры", nullptr, containers_clicked_cb, &s,
                &s.containers_summary);
  } else {
    ui_list_row(panel, kind_secret_caption(kind), nullptr, secret_clicked_cb,
                &s, &s.secret_summary);
    ui_list_row(panel, "Интервал", nullptr, interval_clicked_cb, &s,
                &s.interval_summary);
  }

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

void service_screen_update(ServiceScreen& s, const AppState& state) {
  const ServiceView view = view_for(s.kind, state);

  // Do not rebuild the container list while its modal is open: doing so
  // discards the user's unsaved checkbox changes. The list is rebuilt from
  // the current state when the modal is opened again.
  s.syncing_switch = true;
  if (view.enabled) {
    lv_obj_add_state(s.enable_switch, LV_STATE_CHECKED);
  } else {
    lv_obj_remove_state(s.enable_switch, LV_STATE_CHECKED);
  }
  s.syncing_switch = false;

  char safe_url[160] = {};
  redact_url_for_display(view.url, safe_url, sizeof(safe_url));
  set_label_text_safe(s.url_summary,
                      view.url[0] != '\0' ? safe_url : "Не задан");
  if (s.user_summary != nullptr) {
    set_label_text_safe(s.user_summary,
                        view.user[0] != '\0' ? view.user : "Не задан");
  }
  set_label_text(s.secret_summary, view.secret_set ? "Задан" : "Не задан");

  char buffer[64];
  format_interval(view.interval_s, buffer, sizeof(buffer));
  set_label_text(s.interval_summary, buffer);

  if (s.containers_summary != nullptr) {
    const DockerInfo& docker = state.docker;
    if (docker.selected_count > 0) {
      std::snprintf(buffer, sizeof(buffer), "Выбрано %u из %u",
                    static_cast<unsigned>(docker.selected_count),
                    static_cast<unsigned>(docker.available_count));
    } else if (docker.available_count > 0) {
      const unsigned shown =
          docker.available_count < kMaxDockerContainers
              ? docker.available_count
              : static_cast<unsigned>(kMaxDockerContainers);
      std::snprintf(buffer, sizeof(buffer), "Все (первые %u)", shown);
    } else {
      std::snprintf(buffer, sizeof(buffer), "Список не получен");
    }
    set_label_text(s.containers_summary, buffer);
  }

  const UiColorRole status_color =
      service_color(view.enabled, view.configured, view.online, view.valid);
  set_bg_role_if_changed(s.status_dot, status_color);

  if (view.status[0] != '\0') {
    set_label_text_safe(s.status_label, view.status);
  } else if (!view.enabled) {
    set_label_text(s.status_label, "Выключено");
  } else if (!view.configured) {
    set_label_text(s.status_label, "Не настроено");
  } else if (view.online) {
    set_label_text(s.status_label, "Подключено");
  } else {
    set_label_text(s.status_label, "Нет связи");
  }
  set_text_role_if_changed(s.status_label, status_color);

  /* Freshness, per UI_STYLEGUIDE.md: stay quiet while the data is recent and
   * surface the age only when it is older than three minutes. */
  char fresh[32] = {};
  if (view.valid && format_freshness(state.uptime_s, view.updated_uptime_s,
                                     fresh, sizeof(fresh))) {
    std::snprintf(buffer, sizeof(buffer), "Обновлено %s", fresh);
    set_label_text(s.updated_label, buffer);
    set_text_role_if_changed(s.updated_label, UiColorRole::Amber);
  } else if (view.valid) {
    set_label_text(s.updated_label, "");
    set_text_role_if_changed(s.updated_label, UiColorRole::Muted);
  } else {
    set_label_text(s.updated_label, "Ещё не опрашивался");
    set_text_role_if_changed(s.updated_label, UiColorRole::Muted);
  }

  if (view.enabled && view.configured) {
    lv_obj_remove_state(s.check_button, LV_STATE_DISABLED);
  } else {
    lv_obj_add_state(s.check_button, LV_STATE_DISABLED);
  }
}

void service_edit_field(ServiceScreen& screen, int field) {
  if (field < 0 || field > 2) return;
  if (field == 1 && screen.kind != ServiceKind::Transmission) return;
  open_edit(screen, field);
}

bool service_modal_visible(const ServiceScreen& screen) {
  return screen.edit_modal != nullptr;
}

void service_modal_set_text(ServiceScreen& screen, const char* text) {
  auto* modal = static_cast<EditModal*>(screen.edit_modal);
  if (modal != nullptr && modal->textarea != nullptr) {
    lv_textarea_set_text(modal->textarea, text != nullptr ? text : "");
  }
}

void service_modal_save(ServiceScreen& screen) {
  save_edit(static_cast<EditModal*>(screen.edit_modal));
}

void service_open_interval(ServiceScreen& screen) {
  if (screen.interval_modal != nullptr) return;

  auto* modal = new IntervalModal();
  modal->screen = &screen;
  screen.interval_modal = modal;

  UiModal base = ui_modal_open(false, false);
  modal->overlay = base.overlay;
  lv_obj_t* panel = base.panel;

  char title_text[48];
  std::snprintf(title_text, sizeof(title_text), "Интервал: %s",
                kind_title(screen.kind));
  ui_modal_title(panel, title_text);
  ui_modal_hint(panel, "Как часто опрашивать сервис");

  int count = 0;
  const uint16_t* values = intervals_for(screen.kind, count);
  char options[160] = {};
  size_t used = 0;
  for (int i = 0; i < count; ++i) {
    char label[16];
    format_interval(values[i], label, sizeof(label));
    const int written = std::snprintf(
        options + used, sizeof(options) - used, i == 0 ? "%s" : "\n%s", label);
    if (written < 0 || static_cast<size_t>(written) >= sizeof(options) - used) {
      options[used] = '\0';
      break;
    }
    used += static_cast<size_t>(written);
  }
  const AppState state = g_state.snapshot();
  const ServiceView view = view_for(screen.kind, state);
  modal->current_s = view.interval_s;
  modal->custom_index = -1;
  bool is_preset = false;
  for (int i = 0; i < count; ++i) {
    if (values[i] == view.interval_s) {
      is_preset = true;
      break;
    }
  }
  if (!is_preset) {
    char label[24];
    format_interval(view.interval_s, label, sizeof(label));
    const int written = std::snprintf(options + used, sizeof(options) - used,
                                      "\n%s (сейчас)", label);
    if (written > 0 && static_cast<size_t>(written) < sizeof(options) - used) {
      modal->custom_index = count;
    }
  }

  modal->roller = ui_roller(
      panel, options,
      static_cast<uint16_t>(modal->custom_index >= 0
                                ? modal->custom_index
                                : interval_index(screen.kind, view.interval_s)),
      3);

  lv_obj_t* actions = ui_btn_row(panel);
  ui_button(actions, "Отмена", false, interval_cancel_cb, modal);
  ui_button(actions, "Готово", true, interval_save_cb, modal);
}

bool service_interval_visible(const ServiceScreen& screen) {
  return screen.interval_modal != nullptr;
}

void service_interval_select(ServiceScreen& screen, int index) {
  auto* modal = static_cast<IntervalModal*>(screen.interval_modal);
  if (modal == nullptr || modal->roller == nullptr) return;
  int count = 0;
  intervals_for(screen.kind, count);
  if (modal->custom_index >= 0) ++count;
  if (index < 0) index = 0;
  if (index >= count) index = count - 1;
  lv_roller_set_selected(modal->roller, static_cast<uint16_t>(index),
                         LV_ANIM_OFF);
}

void service_interval_save(ServiceScreen& screen) {
  auto* modal = static_cast<IntervalModal*>(screen.interval_modal);
  if (modal == nullptr || modal->roller == nullptr) return;
  const int index = lv_roller_get_selected(modal->roller);
  const uint16_t custom_s = modal->current_s;
  const bool use_custom =
      modal->custom_index >= 0 && index == modal->custom_index;
  close_interval(modal);
  interval_save(screen, index, custom_s, use_custom);
}

void service_interval_cancel(ServiceScreen& screen) {
  close_interval(static_cast<IntervalModal*>(screen.interval_modal));
}

void update_containers_hint(ContainerModal& modal) {
  int checked = 0;
  for (int i = 0; i < modal.count; ++i) {
    if (modal.checkboxes[i] != nullptr &&
        lv_obj_has_state(modal.checkboxes[i], LV_STATE_CHECKED)) {
      ++checked;
    }
  }
  char buffer[64];
  if (checked == 0) {
    std::snprintf(buffer, sizeof(buffer), "Ничего не выбрано — первые %u",
                  static_cast<unsigned>(kMaxDockerSelected));
  } else {
    std::snprintf(buffer, sizeof(buffer), "Выбрано %d из %u", checked,
                  static_cast<unsigned>(kMaxDockerSelected));
  }
  set_label_text(modal.hint, buffer);
  set_text_role_if_changed(modal.hint,
                           checked > static_cast<int>(kMaxDockerSelected)
                               ? UiColorRole::Red
                               : UiColorRole::Muted);
}

void container_checkbox_cb(lv_event_t* event) {
  auto* modal = static_cast<ContainerModal*>(lv_event_get_user_data(event));
  if (modal != nullptr) update_containers_hint(*modal);
}

void toggle_container_checked(ContainerModal& modal, lv_obj_t* checkbox) {
  if (checkbox == nullptr) return;
  if (lv_obj_has_state(checkbox, LV_STATE_CHECKED)) {
    lv_obj_remove_state(checkbox, LV_STATE_CHECKED);
  } else {
    lv_obj_add_state(checkbox, LV_STATE_CHECKED);
  }
  update_containers_hint(modal);
}

void container_row_cb(lv_event_t* event) {
  auto* context =
      static_cast<ContainerRowContext*>(lv_event_get_user_data(event));
  if (context == nullptr || context->modal == nullptr) return;
  toggle_container_checked(*context->modal, context->checkbox);
}

void containers_cancel_cb(lv_event_t* event) {
  close_containers(static_cast<ContainerModal*>(lv_event_get_user_data(event)));
}

void containers_save_cb(lv_event_t* event) {
  auto* modal = static_cast<ContainerModal*>(lv_event_get_user_data(event));
  if (modal != nullptr && modal->screen != nullptr) {
    service_containers_save(*modal->screen);
  }
}

namespace {
uint32_t container_list_hash(const DockerInfo& docker) {
  uint32_t hash = 2166136261u;
  const uint8_t count = docker.available_count < kMaxDockerAvailable
                            ? docker.available_count
                            : static_cast<uint8_t>(kMaxDockerAvailable);
  for (uint8_t i = 0; i < count; ++i) {
    for (const char* p = docker.available[i].name; *p != '\0'; ++p) {
      hash ^= static_cast<uint8_t>(*p);
      hash *= 16777619u;
    }
    hash ^= 0xFFu;
    hash *= 16777619u;
  }
  return hash;
}

void fill_container_list(ContainerModal& modal, const DockerInfo& docker) {
  if (modal.list == nullptr) return;
  lv_obj_clean(modal.list);
  modal.count = 0;
  for (auto*& checkbox : modal.checkboxes) checkbox = nullptr;
  for (auto& context : modal.row_contexts) context = ContainerRowContext{};
  modal.list_hash = container_list_hash(docker);

  if (docker.available_count == 0) {
    lv_obj_t* empty = make_label(
        modal.list,
        "Список не получен. Закройте окно и нажмите «Проверить сейчас».",
        nullptr);
    lv_obj_set_style_text_font(empty, UI_FONT_CAPTION, 0);
    set_text_role(empty, UiColorRole::Muted);
    lv_obj_set_width(empty, LV_PCT(100));
    lv_label_set_long_mode(empty, LV_LABEL_LONG_MODE_WRAP);
    update_containers_hint(modal);
    return;
  }

  const uint8_t count = docker.available_count < kMaxDockerAvailable
                            ? docker.available_count
                            : static_cast<uint8_t>(kMaxDockerAvailable);
  for (uint8_t i = 0; i < count; ++i) {
    const int index = modal.count;
    std::snprintf(modal.names[index], sizeof(modal.names[index]), "%s",
                  docker.available[i].name);

    lv_obj_t* row = make_flex_row(modal.list, UI_GAP);
    lv_obj_set_size(row, LV_PCT(100), UI_TOUCH_MIN);
    lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
    make_status_dot(row, container_state_color(docker.available[i].state));
    lv_obj_t* name =
        ui_text_line(row, "", UI_FONT_BODY, UiColorRole::Text, true);
    set_label_text_safe(name, modal.names[index]);

    lv_obj_t* checkbox = lv_checkbox_create(row);
    lv_checkbox_set_text(checkbox, "");
    remove_flags(checkbox, LV_OBJ_FLAG_SCROLLABLE);
    const lv_style_selector_t indicator_checked =
        static_cast<lv_style_selector_t>(LV_PART_INDICATOR |
                                         LV_STATE_CHECKED);
    lv_obj_set_style_bg_opa(checkbox, LV_OPA_COVER, LV_PART_INDICATOR);
    set_bg_role(checkbox, UiColorRole::PanelAlt, LV_PART_INDICATOR);
    lv_obj_set_style_border_width(checkbox, UI_BORDER_W, LV_PART_INDICATOR);
    set_border_role(checkbox, UiColorRole::Border, LV_PART_INDICATOR);
    /* Built-in theme symbol uses LV_SYMBOL_OK (U+F00C); Inter caption fonts
     * do not contain that glyph, so use the bundled Montserrat 14 for the
     * indicator mark and dark text for contrast on Accent in every theme. */
    lv_obj_set_style_text_font(checkbox, &lv_font_montserrat_14,
                               LV_PART_INDICATOR);
    set_text_role(checkbox, UiColorRole::DarkText, indicator_checked);
    lv_obj_set_style_bg_image_src(checkbox, LV_SYMBOL_OK, indicator_checked);
    lv_obj_set_style_bg_image_opa(checkbox, LV_OPA_COVER, indicator_checked);
    set_bg_role(checkbox, UiColorRole::Accent, indicator_checked);
    set_border_role(checkbox, UiColorRole::Accent, indicator_checked);
    lv_obj_update_layout(checkbox);
    const int32_t checkbox_h = lv_obj_get_height(checkbox);
    const int32_t hit_pad =
        checkbox_h < UI_TOUCH_MIN ? (UI_TOUCH_MIN - checkbox_h + 1) / 2 : 0;
    lv_obj_set_ext_click_area(checkbox, hit_pad);
    const uint8_t selected_count =
        docker.selected_count < kMaxDockerSelected
            ? docker.selected_count
            : static_cast<uint8_t>(kMaxDockerSelected);
    for (uint8_t s = 0; s < selected_count; ++s) {
      if (std::strcmp(docker.selected[s], modal.names[index]) == 0) {
        lv_obj_add_state(checkbox, LV_STATE_CHECKED);
        break;
      }
    }
    lv_obj_add_event_cb(checkbox, container_checkbox_cb, LV_EVENT_VALUE_CHANGED,
                        &modal);
    modal.checkboxes[index] = checkbox;
    modal.row_contexts[index].modal = &modal;
    modal.row_contexts[index].checkbox = checkbox;
    lv_obj_add_event_cb(row, container_row_cb, LV_EVENT_CLICKED,
                        &modal.row_contexts[index]);
    ++modal.count;
  }
  update_containers_hint(modal);
}

}  // namespace

void service_open_containers(ServiceScreen& screen) {
  if (screen.kind != ServiceKind::Docker || screen.container_modal != nullptr) {
    return;
  }

  const AppState state = g_state.snapshot();
  const DockerInfo& docker = state.docker;
  if (docker.available_count == 0) {
    platform().requestDockerRefresh();
  }

  auto* modal = new ContainerModal();
  modal->screen = &screen;
  screen.container_modal = modal;

  UiModal base = ui_modal_open(false, true);
  modal->overlay = base.overlay;
  lv_obj_t* panel = base.panel;
  ui_modal_title(panel, "Контейнеры Docker");
  modal->hint = ui_modal_hint(panel, "");

  modal->list = make_list_block(panel);
  fill_container_list(*modal, docker);

  lv_obj_t* actions = ui_btn_row(panel);
  ui_button(actions, "Отмена", false, containers_cancel_cb, modal);
  ui_button(actions, "Сохранить", true, containers_save_cb, modal);
}

bool service_containers_visible(const ServiceScreen& screen) {
  return screen.container_modal != nullptr;
}

void service_container_toggle(ServiceScreen& screen, int index) {
  auto* modal = static_cast<ContainerModal*>(screen.container_modal);
  if (modal == nullptr || index < 0 || index >= modal->count) return;
  lv_obj_t* checkbox = modal->checkboxes[index];
  if (checkbox == nullptr) return;
  toggle_container_checked(*modal, checkbox);
}

void service_containers_save(ServiceScreen& screen) {
  auto* modal = static_cast<ContainerModal*>(screen.container_modal);
  if (modal == nullptr) return;

  char copied[kMaxDockerSelected][32] = {};
  const char* names[kMaxDockerSelected] = {};
  int count = 0;
  int checked = 0;
  for (int i = 0; i < modal->count; ++i) {
    if (modal->checkboxes[i] != nullptr &&
        lv_obj_has_state(modal->checkboxes[i], LV_STATE_CHECKED)) {
      ++checked;
      if (count < static_cast<int>(kMaxDockerSelected)) {
        std::snprintf(copied[count], sizeof(copied[count]), "%s",
                      modal->names[i]);
        names[count] = copied[count];
        ++count;
      }
    }
  }
  if (checked > static_cast<int>(kMaxDockerSelected)) {
    char warning[64];
    std::snprintf(warning, sizeof(warning), "Можно выбрать не более %u",
                  static_cast<unsigned>(kMaxDockerSelected));
    set_label_text(modal->hint, warning);
    set_text_role(modal->hint, UiColorRole::Red);
    return;
  }
  close_containers(modal);
  platform().setDockerSelection(names, static_cast<uint8_t>(count));
}

void service_containers_cancel(ServiceScreen& screen) {
  close_containers(static_cast<ContainerModal*>(screen.container_modal));
}

void service_close_modals(ServiceScreen& screen) {
  close_edit(static_cast<EditModal*>(screen.edit_modal));
  close_interval(static_cast<IntervalModal*>(screen.interval_modal));
  close_containers(static_cast<ContainerModal*>(screen.container_modal));
}

#ifdef TABLO_UI_TEST
void service_set_footer_text_for_test(ServiceScreen& screen, const char* text) {
  set_label_text_safe(screen.footer, text);
}
#endif

}  // namespace ui
}  // namespace tablo
