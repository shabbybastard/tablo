#pragma once

#include "core/app_state.h"

namespace tablo {

void ui_init(bool setup_active = false);
void ui_update(const AppState& state);

#ifdef TABLO_UI_TEST
// Deterministic screen switching for the headless native smoke test. These
// helpers are compiled only when tests/ui defines TABLO_UI_TEST.
void ui_test_show_dashboard();
void ui_test_show_dashboard_page(int page);
int ui_test_current_home_page();
void ui_test_go_home();
void ui_test_tick_rotation();
void ui_test_show_settings();
void ui_test_show_schedule();
void ui_test_show_brightness();
void ui_test_set_mode_brightness(int mode, int percent);
void ui_test_show_options();
void ui_test_show_system();
void ui_test_show_external();
void ui_test_open_external_service(int index);
void ui_test_edit_external_ip();
void ui_test_edit_external_token();
bool ui_test_external_modal_visible();
void ui_test_set_external_text(const char* text);
void ui_test_save_external();
void ui_test_open_external_interval();
bool ui_test_external_interval_visible();
void ui_test_external_interval_select(int index);
void ui_test_external_interval_save();
void ui_test_open_rotation_modal();
bool ui_test_rotation_modal_visible();
void ui_test_rotation_set_enabled(bool enabled);
void ui_test_rotation_select(int index);
void ui_test_rotation_save();
void ui_test_rotation_cancel();
void ui_test_service_edit_field(int field);
bool ui_test_service_modal_visible();
void ui_test_service_set_text(const char* text);
void ui_test_service_save();
void ui_test_service_toggle(bool enabled);
void ui_test_service_check();
void ui_test_service_open_interval();
bool ui_test_service_interval_visible();
void ui_test_service_interval_select(int index);
void ui_test_service_interval_save();
void ui_test_service_open_containers();
bool ui_test_service_containers_visible();
void ui_test_service_container_toggle(int index);
void ui_test_service_containers_save();
void ui_test_show_wifi();
void ui_test_click_wifi_connect();
bool ui_test_wifi_password_visible();
void ui_test_dismiss_wifi_password();
void ui_test_click_dashboard_menu();
void ui_test_show_setup();
void ui_test_click_setup_wifi();
void ui_test_click_setup_sd();
void ui_test_show_update_modal(const char* version, const char* status);
void ui_test_hide_update_modal();
bool ui_test_update_modal_visible();
bool ui_test_sd_import_modal_visible();
bool ui_test_version_highlighted();
#endif

}  // namespace tablo
