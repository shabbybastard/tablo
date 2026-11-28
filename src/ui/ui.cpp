#include "ui.h"

#include <cstdint>

#include <lvgl.h>

#include "brightness_screen.h"
#include "dashboard.h"
#include "dashboard_network.h"
#include "external_screen.h"
#include "fonts/fonts.h"
#include "options_screen.h"
#include "schedule_screen.h"
#include "sd_import_modal.h"
#include "service_screen.h"
#include "settings_screen.h"
#include "settings_tabs.h"
#include "setup_screen.h"
#include "system_screen.h"
#include "theme.h"
#include "update_modal.h"
#include "wifi_screen.h"

namespace tablo {
namespace {

ui::Dashboard g_dashboard;
ui::DashboardNetwork g_network;
ui::SettingsScreen g_settings;
ui::OptionsScreen g_options;
ui::WifiScreen g_wifi;
ui::SystemScreen g_system;
ui::ExternalListScreen g_external_list;
ui::ExternalScreen g_external;
ui::ServiceScreen g_docker;
ui::ServiceScreen g_transmission;
ui::ServiceScreen g_opencode;
ui::ServiceScreen* g_active_service = &g_docker;
ui::ScheduleScreen g_schedule;
ui::BrightnessScreen g_brightness;
ui::SetupScreen g_setup;
ui::UpdateModal g_modal;
ui::SdImportModal g_sd_modal;
AppState g_state;
bool g_ready = false;
bool g_auto_shown = false;
DisplayMode g_mode = DisplayMode::Day;
uint32_t g_sd_shown_event = 0;
bool g_setup_active = false;
int g_home_page = 0;
uint32_t g_home_activity_tick = 0;

const char* modal_version() {
  if (g_state.ota.version[0] != '\0') {
    return g_state.ota.version;
  }
  return "";
}

const char* modal_status() {
  if (g_state.ota.downloading) {
    return "Загрузка обновления...";
  }
  return "Доступна новая прошивка";
}

void version_clicked(lv_event_t*) {
#ifdef TABLO_PREVIEW
  const bool allowed = true;
#else
  const bool allowed = g_state.ota.available;
#endif
  if (!allowed) {
    return;
  }
  ui::update_modal_show(g_modal, modal_version(), modal_status());
}

bool is_home_screen(lv_obj_t* screen) {
  return screen == g_dashboard.screen || screen == g_network.screen;
}

lv_obj_t* home_screen() {
  return g_home_page == 1 ? g_network.screen : g_dashboard.screen;
}

void reset_rotation_timer() { g_home_activity_tick = lv_tick_get(); }

void release_service(ui::ServiceScreen& service) {
  if (service.screen == nullptr || service.screen == lv_screen_active()) {
    return;
  }
  ui::service_close_modals(service);
  lv_obj_delete(service.screen);
  service = ui::ServiceScreen{};
}

void release_services_except(lv_obj_t* keep) {
  if (g_docker.screen != keep) release_service(g_docker);
  if (g_transmission.screen != keep) release_service(g_transmission);
  if (g_opencode.screen != keep) release_service(g_opencode);
  if (g_active_service != nullptr && g_active_service->screen == nullptr) {
    g_active_service = nullptr;
  }
}

void refresh_screen(lv_obj_t* target) {
  if (target == nullptr) {
    return;
  }
  if (target == g_dashboard.screen) {
    ui::dashboard_update(g_dashboard, g_state);
  } else if (target == g_network.screen) {
    ui::dashboard_network_update(g_network, g_state);
  } else if (target == g_settings.screen) {
    ui::settings_update(g_settings, g_state);
  } else if (target == g_options.screen) {
    ui::options_update(g_options, g_state);
  } else if (target == g_wifi.screen) {
    ui::wifi_update(g_wifi, g_state);
  } else if (target == g_system.screen) {
    ui::system_screen_update(g_system, g_state);
  } else if (target == g_external_list.screen) {
    ui::external_list_update(g_external_list, g_state);
  } else if (target == g_external.screen) {
    ui::external_screen_update(g_external, g_state);
  } else if (target == g_schedule.screen) {
    ui::schedule_screen_update(g_schedule, g_state);
  } else if (target == g_brightness.screen) {
    ui::brightness_screen_update(g_brightness, g_state);
  } else if (target == g_setup.screen) {
    ui::setup_screen_update(g_setup, g_state);
  } else if (target == g_docker.screen) {
    ui::service_screen_update(g_docker, g_state);
  } else if (target == g_transmission.screen) {
    ui::service_screen_update(g_transmission, g_state);
  } else if (target == g_opencode.screen) {
    ui::service_screen_update(g_opencode, g_state);
  }
}

void load_screen(lv_obj_t* target) {
  if (target == nullptr) {
    return;
  }
  if (target == g_dashboard.screen) {
    g_home_page = 0;
    reset_rotation_timer();
  } else if (target == g_network.screen) {
    g_home_page = 1;
    reset_rotation_timer();
  }
  if (target == lv_screen_active()) {
    return;
  }
  // The RGB panel redraws slowly enough that a cross-fade shows both
  // screens at once; an instant switch is cleaner than the old slide.
  lv_screen_load(target);
  if (g_ready) {
    refresh_screen(target);
  }
  // Service screens are large; keep only the one that is on screen so the
  // LVGL heap has room for the rest of the UI.
  release_services_except(target);
}

bool rotation_blocked() {
  if (g_modal.visible || g_sd_modal.visible) {
    return true;
  }
  if (g_state.ota.downloading || g_state.setup.active || g_setup_active) {
    return true;
  }
  return false;
}

void rotation_check(bool force) {
  if (!g_ready || !is_home_screen(lv_screen_active())) {
    return;
  }
  if (!g_state.rotation_enabled || g_state.rotation_interval_s == 0) {
    return;
  }
  if (rotation_blocked()) {
    return;
  }
  const uint32_t interval_ms =
      static_cast<uint32_t>(g_state.rotation_interval_s) * 1000U;
  if (!force && lv_tick_elaps(g_home_activity_tick) < interval_ms) {
    return;
  }
  load_screen(g_home_page == 0 ? g_network.screen : g_dashboard.screen);
}

void rotation_timer_cb(lv_timer_t*) { rotation_check(false); }

void menu_clicked(lv_event_t*) {
  lv_obj_t* active = lv_screen_active();
  if (active == g_settings.screen || active == g_schedule.screen ||
      active == g_brightness.screen) {
    ui::ui_go_home();
  } else {
    load_screen(g_settings.screen);
  }
}

void schedule_clicked(lv_event_t*) { load_screen(g_schedule.screen); }

void schedule_back_cb(lv_event_t*) { load_screen(g_settings.screen); }

void brightness_clicked(lv_event_t*) { load_screen(g_brightness.screen); }

void brightness_back_cb(lv_event_t*) { load_screen(g_settings.screen); }

void options_back_cb(lv_event_t*) { load_screen(g_settings.screen); }

void system_back_cb(lv_event_t*) { load_screen(g_settings.screen); }

void external_list_back_cb(lv_event_t*) { load_screen(g_settings.screen); }

void purifier_back_cb(lv_event_t*) { load_screen(g_external_list.screen); }

void service_back_cb(lv_event_t*) { load_screen(g_external_list.screen); }

void ensure_service(ui::ServiceScreen& service, ui::ServiceKind kind) {
  if (service.screen == nullptr) {
    ui::service_screen_create(service, kind, version_clicked, service_back_cb);
    ui::theme_register_screen(service.screen);
    ui::service_screen_update(service, g_state);
  }
}

void wifi_clicked(lv_event_t*) {
  ui::wifi_refresh(g_wifi);
  load_screen(g_wifi.screen);
}

void wifi_back_cb(lv_event_t*) { load_screen(g_options.screen); }

void external_open_cb(lv_event_t* event) {
  const auto index =
      static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event))) -
      1;
  switch (index) {
    case 0:
      load_screen(g_external.screen);
      break;
    case 1:
      ensure_service(g_docker, ui::ServiceKind::Docker);
      g_active_service = &g_docker;
      load_screen(g_docker.screen);
      break;
    case 2:
      ensure_service(g_transmission, ui::ServiceKind::Transmission);
      g_active_service = &g_transmission;
      load_screen(g_transmission.screen);
      break;
    case 3:
      ensure_service(g_opencode, ui::ServiceKind::OpenCode);
      g_active_service = &g_opencode;
      load_screen(g_opencode.screen);
      break;
    default:
      break;
  }
}

void navigate_home(lv_dir_t dir) {
  static uint32_t last_nav = 0;
  if (last_nav != 0 && lv_tick_elaps(last_nav) < 350U) {
    return;
  }
  lv_obj_t* active = lv_screen_active();
  lv_obj_t* target = nullptr;
  if (active == g_dashboard.screen && dir == LV_DIR_LEFT) {
    target = g_network.screen;
  } else if (active == g_network.screen && dir == LV_DIR_RIGHT) {
    target = g_dashboard.screen;
  }
  if (!is_home_screen(active)) {
    return;
  }
  last_nav = lv_tick_get();
  reset_rotation_timer();
  if (target != nullptr && target != active) {
    load_screen(target);
  }
}

lv_point_t g_swipe_start{};
bool g_swipe_active = false;

void swipe_pressed(lv_event_t*) {
  lv_indev_t* indev = lv_indev_active();
  if (indev != nullptr) {
    lv_indev_get_point(indev, &g_swipe_start);
  }
  g_swipe_active = true;
}

void swipe_pressing(lv_event_t*) {
  if (!g_swipe_active) {
    return;
  }
  lv_indev_t* indev = lv_indev_active();
  if (indev == nullptr) {
    return;
  }
  lv_point_t point{};
  lv_indev_get_point(indev, &point);
  const int32_t dx = point.x - g_swipe_start.x;
  const int32_t dy = point.y - g_swipe_start.y;
  if (LV_ABS(dx) > 60 && LV_ABS(dx) > LV_ABS(dy) * 3 / 2) {
    g_swipe_active = false;
    navigate_home(dx < 0 ? LV_DIR_LEFT : LV_DIR_RIGHT);
  }
}

void swipe_released(lv_event_t*) { g_swipe_active = false; }

void attach_home_swipes(lv_obj_t* screen) {
  if (screen == nullptr) {
    return;
  }
  lv_obj_add_event_cb(screen, swipe_pressed, LV_EVENT_PRESSED, nullptr);
  lv_obj_add_event_cb(screen, swipe_pressing, LV_EVENT_PRESSING, nullptr);
  lv_obj_add_event_cb(screen, swipe_released, LV_EVENT_RELEASED, nullptr);
}

}  // namespace

namespace ui {
void ui_go_home() { load_screen(home_screen()); }

void ui_show_settings_tab(int tab) {
  if (tab == 1) {
    load_screen(g_options.screen);
  } else if (tab == 2) {
    load_screen(g_system.screen);
  } else if (tab == 3) {
    load_screen(g_external_list.screen);
  } else {
    load_screen(g_settings.screen);
  }
}
}  // namespace ui

void ui_init(bool setup_active) {
  if (g_ready) {
    return;
  }

  ui::theme_init();
  lv_display_t* display = lv_display_get_default();
  if (display != nullptr) {
    lv_theme_default_init(display, ui::palette().accent, ui::palette().green,
                          true, &ui_font_14);
  }

  ui::dashboard_create(g_dashboard, version_clicked, nullptr, menu_clicked);
  ui::dashboard_network_create(g_network, version_clicked, menu_clicked);
  ui::settings_create(g_settings, version_clicked, nullptr, menu_clicked,
                      schedule_clicked, brightness_clicked);
  ui::options_create(g_options, version_clicked, options_back_cb, wifi_clicked);
  ui::wifi_create(g_wifi, version_clicked, wifi_back_cb);
  ui::system_screen_create(g_system, version_clicked, system_back_cb);
  ui::external_list_create(g_external_list, version_clicked,
                           external_list_back_cb, external_open_cb);
  ui::external_screen_create(g_external, version_clicked, purifier_back_cb);
  ui::schedule_screen_create(g_schedule, schedule_back_cb);
  ui::brightness_screen_create(g_brightness, brightness_back_cb);
  ui::setup_screen_create(g_setup);
  ui::update_modal_create(g_modal);
  ui::sd_import_modal_create(g_sd_modal);

  lv_obj_t* screens[] = {
      g_dashboard.screen,    g_network.screen,     g_settings.screen,
      g_options.screen,      g_wifi.screen,        g_system.screen,
      g_external_list.screen, g_external.screen,   g_schedule.screen,
      g_brightness.screen,   g_setup.screen,
  };
  for (lv_obj_t* screen : screens) {
    ui::theme_register_screen(screen);
  }

  ui::setup_screen_update(g_setup, g_state);

  attach_home_swipes(g_dashboard.screen);
  attach_home_swipes(g_network.screen);

  g_setup_active = setup_active;
  if (setup_active && g_setup.screen != nullptr) {
    lv_screen_load(g_setup.screen);
  } else if (g_dashboard.screen != nullptr) {
    load_screen(g_dashboard.screen);
  }
  g_ready = true;
  lv_timer_create(rotation_timer_cb, 1000, nullptr);
}

void ui_update(const AppState& state) {
  if (!g_ready) {
    return;
  }
  g_state = state;

  if (g_state.display_mode != g_mode) {
    g_mode = g_state.display_mode;
    ui::theme_apply(g_mode);
  }

  // Only the visible screen needs a state refresh. Updating hidden screens
  // invalidates display areas and forces useless partial redraws, which shows
  // up as flicker on the RGB panel. Hidden screens are refreshed by
  // load_screen() when they become visible.
  refresh_screen(lv_screen_active());
  ui::update_modal_update(g_modal, g_state);

  const bool setup_active = g_state.setup.active || g_setup_active;
  if (!setup_active) {
    if (!g_state.ota.downloading &&
        (g_state.sd_import.pending || g_state.sd_import.invalid) &&
        g_state.sd_import.event_id != 0 &&
        g_state.sd_import.event_id != g_sd_shown_event) {
      g_sd_shown_event = g_state.sd_import.event_id;
      ui::sd_import_modal_show(g_sd_modal, g_state.sd_import);
    } else {
      ui::sd_import_modal_update(g_sd_modal, g_state.sd_import);
    }
  } else if (g_sd_modal.visible) {
    ui::sd_import_modal_hide(g_sd_modal);
  }

#ifndef TABLO_PREVIEW
  if (!setup_active && !g_auto_shown && g_state.ota.available) {
    g_auto_shown = true;
    ui::update_modal_show(g_modal, modal_version(), modal_status());
  }
#endif
}

#ifdef TABLO_UI_TEST
void ui_test_show_dashboard() {
  if (g_ready && g_dashboard.screen != nullptr) {
    load_screen(g_dashboard.screen);
  }
}

void ui_test_show_dashboard_page(int page) {
  if (!g_ready) return;
  load_screen(page == 1 ? g_network.screen : g_dashboard.screen);
}

int ui_test_current_home_page() { return g_home_page; }

void ui_test_go_home() { ui::ui_go_home(); }

void ui_test_tick_rotation() { rotation_check(true); }

void ui_test_show_settings() {
  if (g_ready && g_settings.screen != nullptr) {
    lv_screen_load(g_settings.screen);
  }
}

void ui_test_show_schedule() {
  if (g_ready && g_schedule.screen != nullptr) {
    lv_screen_load(g_schedule.screen);
  }
}

void ui_test_show_brightness() {
  if (g_ready && g_brightness.screen != nullptr) {
    lv_screen_load(g_brightness.screen);
  }
}

void ui_test_set_mode_brightness(int mode, int percent) {
  if (!g_ready || mode < 0 ||
      mode >= static_cast<int>(ui::BrightnessMode::Count)) {
    return;
  }
  ui::BrightnessControl& control = g_brightness.controls[mode];
  if (control.slider == nullptr) return;
  lv_slider_set_value(control.slider, percent, LV_ANIM_OFF);
  lv_obj_send_event(control.slider, LV_EVENT_VALUE_CHANGED, nullptr);
}

void ui_test_show_options() {
  if (g_ready && g_options.screen != nullptr) {
    lv_screen_load(g_options.screen);
  }
}

void ui_test_show_system() {
  if (g_ready && g_system.screen != nullptr) {
    lv_screen_load(g_system.screen);
  }
}

void ui_test_show_external() {
  if (g_ready && g_external_list.screen != nullptr) {
    load_screen(g_external_list.screen);
  }
}

void ui_test_open_external_service(int index) {
  if (!g_ready) return;
  if (index == 0) {
    load_screen(g_external.screen);
  } else if (index == 1) {
    ensure_service(g_docker, ui::ServiceKind::Docker);
    g_active_service = &g_docker;
    load_screen(g_docker.screen);
  } else if (index == 2) {
    ensure_service(g_transmission, ui::ServiceKind::Transmission);
    g_active_service = &g_transmission;
    load_screen(g_transmission.screen);
  } else if (index == 3) {
    ensure_service(g_opencode, ui::ServiceKind::OpenCode);
    g_active_service = &g_opencode;
    load_screen(g_opencode.screen);
  }
}

void ui_test_edit_external_ip() { ui::external_edit_ip(g_external); }

void ui_test_edit_external_token() { ui::external_edit_token(g_external); }

bool ui_test_external_modal_visible() {
  return ui::external_modal_visible(g_external);
}

void ui_test_set_external_text(const char* text) {
  ui::external_modal_set_text(g_external, text);
}

void ui_test_save_external() { ui::external_modal_save(g_external); }

void ui_test_open_external_interval() {
  ui::external_open_interval(g_external);
}

bool ui_test_external_interval_visible() {
  return ui::external_interval_visible(g_external);
}

void ui_test_external_interval_select(int index) {
  ui::external_interval_select(g_external, index);
}

void ui_test_external_interval_save() {
  ui::external_interval_save(g_external);
}

void ui_test_open_rotation_modal() { ui::options_open_rotation(g_options); }

bool ui_test_rotation_modal_visible() {
  return ui::options_rotation_modal_visible(g_options);
}

void ui_test_rotation_set_enabled(bool enabled) {
  ui::options_rotation_set_enabled(g_options, enabled);
}

void ui_test_rotation_select(int index) {
  ui::options_rotation_select(g_options, index);
}

void ui_test_rotation_save() { ui::options_rotation_save(g_options); }

void ui_test_rotation_cancel() { ui::options_rotation_cancel(g_options); }

void ui_test_service_edit_field(int field) {
  if (g_active_service == nullptr) return;
  ui::service_edit_field(*g_active_service, field);
}

bool ui_test_service_modal_visible() {
  return g_active_service != nullptr &&
         ui::service_modal_visible(*g_active_service);
}

void ui_test_service_set_text(const char* text) {
  if (g_active_service == nullptr) return;
  ui::service_modal_set_text(*g_active_service, text);
}

void ui_test_service_save() {
  if (g_active_service == nullptr) return;
  ui::service_modal_save(*g_active_service);
}

void ui_test_service_toggle(bool enabled) {
  if (g_active_service == nullptr ||
      g_active_service->enable_switch == nullptr) {
    return;
  }
  if (enabled) {
    lv_obj_add_state(g_active_service->enable_switch, LV_STATE_CHECKED);
  } else {
    lv_obj_remove_state(g_active_service->enable_switch, LV_STATE_CHECKED);
  }
  lv_obj_send_event(g_active_service->enable_switch, LV_EVENT_VALUE_CHANGED,
                    nullptr);
}

void ui_test_service_check() {
  if (g_active_service == nullptr ||
      g_active_service->check_button == nullptr) {
    return;
  }
  lv_obj_send_event(g_active_service->check_button, LV_EVENT_CLICKED,
                    nullptr);
}

void ui_test_service_open_interval() {
  if (g_active_service == nullptr) return;
  ui::service_open_interval(*g_active_service);
}

bool ui_test_service_interval_visible() {
  return g_active_service != nullptr &&
         ui::service_interval_visible(*g_active_service);
}

void ui_test_service_interval_select(int index) {
  if (g_active_service == nullptr) return;
  ui::service_interval_select(*g_active_service, index);
}

void ui_test_service_interval_save() {
  if (g_active_service == nullptr) return;
  ui::service_interval_save(*g_active_service);
}

void ui_test_service_open_containers() {
  if (g_active_service == nullptr) return;
  ui::service_open_containers(*g_active_service);
}

bool ui_test_service_containers_visible() {
  return g_active_service != nullptr &&
         ui::service_containers_visible(*g_active_service);
}

void ui_test_service_container_toggle(int index) {
  if (g_active_service == nullptr) return;
  ui::service_container_toggle(*g_active_service, index);
}

void ui_test_service_containers_save() {
  if (g_active_service == nullptr) return;
  ui::service_containers_save(*g_active_service);
}

void ui_test_show_wifi() {
  if (g_ready && g_wifi.screen != nullptr) {
    ui::wifi_refresh(g_wifi);
    lv_screen_load(g_wifi.screen);
  }
}

void ui_test_click_wifi_connect() {
  if (g_wifi.connect_button != nullptr) {
    lv_obj_send_event(g_wifi.connect_button, LV_EVENT_CLICKED, nullptr);
  }
}

bool ui_test_wifi_password_visible() {
  return g_wifi.password_modal != nullptr;
}

void ui_test_dismiss_wifi_password() { ui::wifi_hide_password(g_wifi); }

void ui_test_click_dashboard_menu() {
  if (g_dashboard.status.menu_button != nullptr) {
    lv_obj_send_event(g_dashboard.status.menu_button, LV_EVENT_CLICKED, nullptr);
  }
}

void ui_test_show_setup() {
  if (g_ready && g_setup.screen != nullptr) {
    lv_screen_load(g_setup.screen);
  }
}

void ui_test_click_setup_wifi() {
  if (g_setup.wifi_button != nullptr) {
    lv_obj_send_event(g_setup.wifi_button, LV_EVENT_CLICKED, nullptr);
  }
}

void ui_test_click_setup_sd() {
  if (g_setup.sd_button != nullptr) {
    lv_obj_send_event(g_setup.sd_button, LV_EVENT_CLICKED, nullptr);
  }
}

void ui_test_show_update_modal(const char* version, const char* status) {
  if (g_ready) {
    ui::update_modal_show(g_modal, version, status);
  }
}

void ui_test_hide_update_modal() { ui::update_modal_hide(g_modal); }

bool ui_test_update_modal_visible() { return g_modal.visible; }

bool ui_test_sd_import_modal_visible() { return g_sd_modal.visible; }

bool ui_test_version_highlighted() {
  if (g_dashboard.status.version == nullptr) {
    return false;
  }
  return lv_obj_get_style_text_font(g_dashboard.status.version, 0) ==
         &ui_font_14_bold;
}
#endif

}  // namespace tablo
