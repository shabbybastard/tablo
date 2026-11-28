#include "service_screen.h"

#include <cstdio>
#include <cstring>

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

const uint16_t kDockerIntervals[] = {30, 60, 300, 600, 1800, 3600};
const uint16_t kTransmissionIntervals[] = {10, 15, 30, 60, 300, 600};
const uint16_t kOpenCodeIntervals[] = {30, 60, 300, 600, 1800, 3600};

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

bool valid_https_url(const char* url) { return settings_valid_url(url); }

lv_color_t service_color(bool enabled, bool configured, bool online,
                         bool valid) {
  if (!enabled) return palette().muted;
  if (!configured) return palette().red;
  if (online) return palette().green;
  return valid ? palette().amber : palette().red;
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

void apply_config(ServiceScreen& screen, const ServiceView& view,
                  const char* url, const char* user, const char* secret,
                  bool enabled, uint16_t interval_s) {
  const char* safe_url = url != nullptr ? url : "";
  const char* safe_user = user != nullptr ? user : "";
  const char* safe_secret = secret != nullptr ? secret : "";
  (void)view;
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

lv_obj_t* make_edit_row(lv_obj_t* parent, int32_t y, const char* caption,
                        lv_event_cb_t callback, ServiceScreen* screen,
                        lv_obj_t** summary) {
  lv_obj_t* button = lv_button_create(parent);
  lv_obj_remove_style_all(button);
  make_ghost_button(button);
  lv_obj_set_pos(button, 20, y);
  lv_obj_set_size(button, 416, 34);
  lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, screen);

  lv_obj_t* label = make_label(button, caption, &theme().text18);
  lv_obj_set_pos(label, 10, 5);
  lv_obj_set_size(label, 150, 26);

  *summary = make_label(button, "", &theme().muted14);
  lv_obj_set_pos(*summary, 150, 7);
  lv_obj_set_size(*summary, 236, 22);
  lv_obj_set_style_text_align(*summary, LV_TEXT_ALIGN_RIGHT, 0);
  lv_label_set_long_mode(*summary, LV_LABEL_LONG_MODE_DOTS);

  lv_obj_t* arrow = make_label(button, ">", &theme().accent14);
  lv_obj_set_pos(arrow, 386, 6);
  lv_obj_set_size(arrow, 20, 22);
  lv_obj_set_style_text_align(arrow, LV_TEXT_ALIGN_RIGHT, 0);
  return button;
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

struct ContainerModal {
  ServiceScreen* screen = nullptr;
  lv_obj_t* overlay = nullptr;
  lv_obj_t* hint = nullptr;
  lv_obj_t* list = nullptr;
  lv_obj_t* checkboxes[kMaxDockerAvailable] = {};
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
      if (view.enabled) {
        lv_label_set_text(modal->hint, "Введите URL сервиса");
        lv_obj_set_style_text_color(modal->hint, palette().red, 0);
        return;
      }
    } else if (!valid_url(text) && !valid_https_url(text)) {
      lv_label_set_text(modal->hint, "URL: http:// или https://");
      lv_obj_set_style_text_color(modal->hint, palette().red, 0);
      return;
    }
    close_edit(modal);
    apply_config(*screen, view, text, view.user, "", view.enabled,
                 view.interval_s);
    return;
  }

  if (modal->field == 1) {
    close_edit(modal);
    apply_config(*screen, view, view.url, text, "", view.enabled,
                 view.interval_s);
    return;
  }

  if (text[0] == '\0') {
    close_edit(modal);
    return;
  }
  close_edit(modal);
  apply_config(*screen, view, view.url, view.user, text, view.enabled,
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

  modal->overlay = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(modal->overlay);
  lv_obj_set_pos(modal->overlay, 0, 0);
  lv_obj_set_size(modal->overlay, 480, 480);
  lv_obj_set_style_bg_color(modal->overlay, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(modal->overlay, LV_OPA_60, 0);
  remove_flags(modal->overlay, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(modal->overlay, LV_OBJ_FLAG_CLICKABLE);

  lv_obj_t* panel = make_card(modal->overlay, 10, 10, 460, 460);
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
  lv_obj_t* title = make_label(panel, title_text, &theme().text28);
  lv_obj_set_pos(title, 18, 10);
  lv_obj_set_size(title, 424, 36);

  const char* hint_text = is_url
                              ? kind_url_placeholder(screen.kind)
                              : (is_user ? "Необязательно"
                                         : (view.secret_set
                                                ? "Пусто - оставить текущий"
                                                : "Секрет не задан"));
  modal->hint = make_label(panel, hint_text, &theme().muted14);
  lv_obj_set_pos(modal->hint, 18, 46);
  lv_obj_set_size(modal->hint, 424, 20);
  lv_label_set_long_mode(modal->hint, LV_LABEL_LONG_MODE_DOTS);

  modal->textarea = lv_textarea_create(panel);
  lv_obj_set_pos(modal->textarea, 18, 74);
  lv_obj_set_size(modal->textarea, 424, 48);
  lv_textarea_set_one_line(modal->textarea, true);
  lv_textarea_set_max_length(modal->textarea,
                             is_url ? 127 : (is_user ? 31 : 63));
  lv_textarea_set_placeholder_text(
      modal->textarea,
      is_url ? kind_url_placeholder(screen.kind)
             : (is_user ? "Логин" : kind_secret_caption(screen.kind)));
  if (!is_url && !is_user) {
    lv_textarea_set_password_mode(modal->textarea, true);
  }
  lv_obj_add_style(modal->textarea, &theme().text18, 0);
  if (is_url && view.url[0] != '\0') {
    char safe_url[160] = {};
    redact_url_for_display(view.url, safe_url, sizeof(safe_url));
    lv_textarea_set_text(modal->textarea, safe_url);
  } else if (is_user && view.user[0] != '\0') {
    lv_textarea_set_text(modal->textarea, view.user);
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
  lv_obj_add_event_cb(cancel, edit_cancel_cb, LV_EVENT_CLICKED, modal);
  lv_obj_t* cancel_label = make_label(cancel, "Отмена", &theme().text18);
  lv_obj_set_size(cancel_label, 130, 24);
  lv_obj_set_style_text_align(cancel_label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(cancel_label);

  lv_obj_t* save = lv_button_create(panel);
  lv_obj_set_pos(save, 322, 404);
  lv_obj_set_size(save, 120, 42);
  make_primary_button(save);
  lv_obj_add_event_cb(save, edit_save_cb, LV_EVENT_CLICKED, modal);
  lv_obj_t* save_label = make_label(save, "Сохранить", nullptr);
  lv_obj_set_style_text_font(save_label, &ui_font_18, 0);
  lv_obj_set_style_text_color(save_label, palette().dark_text, 0);
  lv_obj_set_size(save_label, 110, 24);
  lv_obj_set_style_text_align(save_label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(save_label);

  if (!is_url && !is_user && view.secret_set) {
    lv_obj_t* clear = lv_button_create(panel);
    lv_obj_set_pos(clear, 18, 404);
    lv_obj_set_size(clear, 140, 42);
    make_ghost_button(clear);
    lv_obj_add_event_cb(clear, edit_clear_cb, LV_EVENT_CLICKED, modal);
    lv_obj_t* clear_label = make_label(clear, "Удалить", &theme().text18);
    lv_obj_set_size(clear_label, 130, 24);
    lv_obj_set_style_text_align(clear_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(clear_label);
  }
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
  apply_config(screen, view, view.url, view.user, "", view.enabled,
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
  if (enabled && (!valid_url(view.url) && !valid_https_url(view.url))) {
    screen->syncing_switch = true;
    lv_obj_remove_state(screen->enable_switch, LV_STATE_CHECKED);
    screen->syncing_switch = false;
    set_label_text(screen->footer, "Сначала задайте URL сервиса");
    return;
  }
  apply_config(*screen, view, view.url, view.user, "", enabled,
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
  s.kind = kind;

  lv_obj_t* scr = lv_obj_create(nullptr);
  lv_obj_remove_style_all(scr);
  lv_obj_add_style(scr, &theme().screen, 0);
  remove_flags(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_scrollbar_mode(scr, LV_SCROLLBAR_MODE_OFF);
  s.screen = scr;

  status_bar_create(s.status, scr, "←", menu_cb, version_cb);
  settings_tabs_create(scr, 3);

  lv_obj_t* title = make_label(scr, kind_title(kind), &theme().text28);
  lv_obj_set_pos(title, 14, 94);
  lv_obj_set_size(title, 452, 32);

  lv_obj_t* panel = make_card(scr, 12, 134, 456, 286);

  lv_obj_t* enable_caption = make_label(panel, "Опрос сервиса",
                                        &theme().text18);
  lv_obj_set_pos(enable_caption, 20, 4);
  lv_obj_set_size(enable_caption, 300, 26);

  s.enable_switch = lv_switch_create(panel);
  lv_obj_set_pos(s.enable_switch, 390, 4);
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

  lv_obj_t* hint = make_label(panel, kind_hint(kind), &theme().muted14);
  lv_obj_set_pos(hint, 20, 26);
  lv_obj_set_size(hint, 416, 16);

  make_divider(panel, 20, 42, 416);

  make_edit_row(panel, 48, "URL", url_clicked_cb, &s, &s.url_summary);

  if (kind == ServiceKind::Transmission) {
    make_edit_row(panel, 86, "Логин", user_clicked_cb, &s, &s.user_summary);
    make_edit_row(panel, 124, "Пароль", secret_clicked_cb, &s,
                  &s.secret_summary);
    make_edit_row(panel, 162, "Интервал", interval_clicked_cb, &s,
                  &s.interval_summary);
  } else if (kind == ServiceKind::Docker) {
    make_edit_row(panel, 86, "Токен", secret_clicked_cb, &s,
                  &s.secret_summary);
    make_edit_row(panel, 124, "Интервал", interval_clicked_cb, &s,
                  &s.interval_summary);
    make_edit_row(panel, 162, "Контейнеры", containers_clicked_cb, &s,
                  &s.containers_summary);
  } else {
    make_edit_row(panel, 86, kind_secret_caption(kind), secret_clicked_cb, &s,
                  &s.secret_summary);
    make_edit_row(panel, 124, "Интервал", interval_clicked_cb, &s,
                  &s.interval_summary);
  }

  if (kind == ServiceKind::Transmission || kind == ServiceKind::Docker) {
    make_divider(panel, 20, 202, 416);
    s.status_dot = make_dot(panel, 20, 212, 10, palette().muted);
    s.status_label = make_label(panel, "Не настроено", &theme().text14);
    lv_obj_set_pos(s.status_label, 38, 206);
    lv_obj_set_size(s.status_label, 398, 20);
    s.updated_label = make_label(panel, "Ещё не опрашивался",
                                 &theme().muted14);
    lv_obj_set_pos(s.updated_label, 20, 228);
    lv_obj_set_size(s.updated_label, 416, 18);
    s.check_button = lv_button_create(panel);
    lv_obj_set_pos(s.check_button, 20, 250);
    lv_obj_set_size(s.check_button, 200, 30);
  } else {
    make_divider(panel, 20, 166, 416);
    s.status_dot = make_dot(panel, 20, 176, 10, palette().muted);
    s.status_label = make_label(panel, "Не настроено", &theme().text14);
    lv_obj_set_pos(s.status_label, 38, 170);
    lv_obj_set_size(s.status_label, 398, 20);
    s.updated_label = make_label(panel, "Ещё не опрашивался",
                                 &theme().muted14);
    lv_obj_set_pos(s.updated_label, 20, 194);
    lv_obj_set_size(s.updated_label, 416, 18);
    s.check_button = lv_button_create(panel);
    lv_obj_set_pos(s.check_button, 20, 224);
    lv_obj_set_size(s.check_button, 200, 30);
  }

  lv_label_set_long_mode(s.status_label, LV_LABEL_LONG_MODE_DOTS);
  lv_label_set_long_mode(s.updated_label, LV_LABEL_LONG_MODE_DOTS);

  make_primary_button(s.check_button);
  lv_obj_add_event_cb(s.check_button, check_clicked_cb, LV_EVENT_CLICKED, &s);
  lv_obj_t* check_label = make_label(s.check_button, "Проверить сейчас",
                                      nullptr);
  lv_obj_set_style_text_font(check_label, &ui_font_14, 0);
  lv_obj_set_style_text_color(check_label, palette().dark_text, 0);
  lv_obj_set_size(check_label, 194, 22);
  lv_obj_set_style_text_align(check_label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(check_label);

  lv_obj_t* check_hint = make_label(panel, "Обновление вручную",
                                     &theme().muted14);
  lv_obj_set_pos(
      check_hint, 230,
      (kind == ServiceKind::Transmission || kind == ServiceKind::Docker) ? 258
                                                                        : 230);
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

void service_screen_update(ServiceScreen& s, const AppState& state) {
  status_bar_update(s.status, state);
  const ServiceView view = view_for(s.kind, state);

  if (s.kind == ServiceKind::Docker && s.container_modal != nullptr) {
    auto* modal = static_cast<ContainerModal*>(s.container_modal);
    if (modal->list != nullptr &&
        modal->list_hash != container_list_hash(state.docker)) {
      fill_container_list(*modal, state.docker);
    }
  }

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
  set_label_text(s.secret_summary,
                 view.secret_set ? "Задан" : "Не задан");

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

  set_bg_color_if_changed(
      s.status_dot,
      service_color(view.enabled, view.configured, view.online, view.valid));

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

  if (view.valid) {
    uint32_t age = 0;
    if (state.uptime_s >= view.updated_uptime_s) {
      age = state.uptime_s - view.updated_uptime_s;
    }
    if (age < 60U) {
      set_label_text(s.updated_label, "Обновлено только что");
    } else if (age < 3600U) {
      std::snprintf(buffer, sizeof(buffer), "Обновлено %u мин назад",
                    static_cast<unsigned>(age / 60U));
      set_label_text(s.updated_label, buffer);
    } else {
      std::snprintf(buffer, sizeof(buffer), "Обновлено %u ч назад",
                    static_cast<unsigned>(age / 3600U));
      set_label_text(s.updated_label, buffer);
    }
  } else {
    set_label_text(s.updated_label, "Ещё не опрашивался");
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

  modal->overlay = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(modal->overlay);
  lv_obj_set_pos(modal->overlay, 0, 0);
  lv_obj_set_size(modal->overlay, 480, 480);
  lv_obj_set_style_bg_color(modal->overlay, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(modal->overlay, LV_OPA_60, 0);
  remove_flags(modal->overlay, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(modal->overlay, LV_OBJ_FLAG_CLICKABLE);

  lv_obj_t* panel = make_card(modal->overlay, 50, 70, 380, 340);
  char title_text[48];
  std::snprintf(title_text, sizeof(title_text), "Интервал: %s",
                kind_title(screen.kind));
  lv_obj_t* title = make_label(panel, title_text, &theme().text28);
  lv_obj_set_pos(title, 20, 12);
  lv_obj_set_size(title, 340, 40);

  lv_obj_t* hint = make_label(panel, "Как часто опрашивать сервис",
                              &theme().muted14);
  lv_obj_set_pos(hint, 20, 50);
  lv_obj_set_size(hint, 340, 18);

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
    const int written = std::snprintf(options + used,
                                      sizeof(options) - used, "\n%s (сейчас)",
                                      label);
    if (written > 0 && static_cast<size_t>(written) < sizeof(options) - used) {
      modal->custom_index = count;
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
                                : interval_index(screen.kind, view.interval_s)),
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

bool service_interval_visible(const ServiceScreen& screen) {
  return screen.interval_modal != nullptr;
}

void service_interval_select(ServiceScreen& screen, int index) {
  auto* modal = static_cast<IntervalModal*>(screen.interval_modal);
  if (modal == nullptr || modal->roller == nullptr) return;
  int count = 0;
  intervals_for(screen.kind, count);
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
    std::snprintf(buffer, sizeof(buffer), "Ничего не выбрано — первые 5");
  } else {
    std::snprintf(buffer, sizeof(buffer), "Выбрано %d из 5", checked);
  }
  set_label_text(modal.hint, buffer);
  lv_obj_set_style_text_color(
      modal.hint, checked > 5 ? palette().red : palette().muted, 0);
}

void container_checkbox_cb(lv_event_t* event) {
  auto* modal = static_cast<ContainerModal*>(lv_event_get_user_data(event));
  if (modal != nullptr) update_containers_hint(*modal);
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
  modal.list_hash = container_list_hash(docker);

  if (docker.available_count == 0) {
    lv_obj_t* empty = make_label(
        modal.list,
        "Список не получен. Закройте окно и нажмите «Проверить сейчас».",
        &theme().muted14);
    lv_obj_set_pos(empty, 6, 6);
    lv_obj_set_size(empty, 400, 60);
    lv_label_set_long_mode(empty, LV_LABEL_LONG_MODE_WRAP);
  } else {
    const uint8_t count = docker.available_count < kMaxDockerAvailable
                              ? docker.available_count
                              : static_cast<uint8_t>(kMaxDockerAvailable);
    for (uint8_t i = 0; i < count; ++i) {
      lv_obj_t* checkbox = lv_checkbox_create(modal.list);
      lv_obj_add_style(checkbox, &theme().text14, 0);
      lv_obj_set_pos(checkbox, 6, 4 + static_cast<int32_t>(i) * 30);
      lv_obj_set_size(checkbox, 400, 28);
      const int index = modal.count;
      std::snprintf(modal.names[index], sizeof(modal.names[index]), "%s",
                    docker.available[i].name);
      lv_checkbox_set_text(checkbox, modal.names[index]);
      const uint8_t selected_count =
          docker.selected_count < 5 ? docker.selected_count : 5;
      for (uint8_t s = 0; s < selected_count; ++s) {
        if (std::strcmp(docker.selected[s], modal.names[index]) == 0) {
          lv_obj_add_state(checkbox, LV_STATE_CHECKED);
          break;
        }
      }
      lv_obj_add_event_cb(checkbox, container_checkbox_cb,
                          LV_EVENT_VALUE_CHANGED, &modal);
      modal.checkboxes[index] = checkbox;
      ++modal.count;
    }
    update_containers_hint(modal);
  }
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

  modal->overlay = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(modal->overlay);
  lv_obj_set_pos(modal->overlay, 0, 0);
  lv_obj_set_size(modal->overlay, 480, 480);
  lv_obj_set_style_bg_color(modal->overlay, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(modal->overlay, LV_OPA_60, 0);
  remove_flags(modal->overlay, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(modal->overlay, LV_OBJ_FLAG_CLICKABLE);

  lv_obj_t* panel = make_card(modal->overlay, 10, 10, 460, 460);
  lv_obj_t* title = make_label(panel, "Контейнеры Docker", &theme().text28);
  lv_obj_set_pos(title, 18, 8);
  lv_obj_set_size(title, 424, 34);

  modal->hint = make_label(panel, "Выберите до 5; пусто — первые 5",
                           &theme().muted14);
  lv_obj_set_pos(modal->hint, 18, 46);
  lv_obj_set_size(modal->hint, 424, 18);
  lv_label_set_long_mode(modal->hint, LV_LABEL_LONG_MODE_DOTS);

  modal->list = lv_obj_create(panel);
  lv_obj_remove_style_all(modal->list);
  lv_obj_add_style(modal->list, &theme().card, 0);
  lv_obj_set_pos(modal->list, 18, 70);
  lv_obj_set_size(modal->list, 424, 250);
  lv_obj_set_style_pad_all(modal->list, 6, 0);
  lv_obj_add_flag(modal->list, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(modal->list, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(modal->list, LV_SCROLLBAR_MODE_AUTO);
  fill_container_list(*modal, docker);

  lv_obj_t* cancel = lv_button_create(panel);
  lv_obj_set_pos(cancel, 18, 332);
  lv_obj_set_size(cancel, 190, 42);
  make_ghost_button(cancel);
  lv_obj_add_event_cb(cancel, containers_cancel_cb, LV_EVENT_CLICKED, modal);
  lv_obj_t* cancel_label = make_label(cancel, "Отмена", &theme().text18);
  lv_obj_set_size(cancel_label, 184, 24);
  lv_obj_set_style_text_align(cancel_label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(cancel_label);

  lv_obj_t* save = lv_button_create(panel);
  lv_obj_set_pos(save, 224, 332);
  lv_obj_set_size(save, 218, 42);
  make_primary_button(save);
  lv_obj_add_event_cb(save, containers_save_cb, LV_EVENT_CLICKED, modal);
  lv_obj_t* save_label = make_label(save, "Сохранить", nullptr);
  lv_obj_set_style_text_font(save_label, &ui_font_18, 0);
  lv_obj_set_style_text_color(save_label, palette().dark_text, 0);
  lv_obj_set_size(save_label, 210, 24);
  lv_obj_set_style_text_align(save_label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(save_label);
}

bool service_containers_visible(const ServiceScreen& screen) {
  return screen.container_modal != nullptr;
}

void service_container_toggle(ServiceScreen& screen, int index) {
  auto* modal = static_cast<ContainerModal*>(screen.container_modal);
  if (modal == nullptr || index < 0 || index >= modal->count) return;
  lv_obj_t* checkbox = modal->checkboxes[index];
  if (checkbox == nullptr) return;
  if (lv_obj_has_state(checkbox, LV_STATE_CHECKED)) {
    lv_obj_remove_state(checkbox, LV_STATE_CHECKED);
  } else {
    lv_obj_add_state(checkbox, LV_STATE_CHECKED);
  }
  update_containers_hint(*modal);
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
    set_label_text(modal->hint, "Можно выбрать не более 5");
    lv_obj_set_style_text_color(modal->hint, palette().red, 0);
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

}  // namespace ui
}  // namespace tablo
