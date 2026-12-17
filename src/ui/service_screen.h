#pragma once

#include <cstdint>

#include <lvgl.h>

#include "core/app_state.h"

namespace tablo {
namespace ui {

enum class ServiceKind : uint8_t {
  Docker = 0,
  Transmission = 1,
  OpenCode = 2,
};

struct ServiceScreen {
  lv_obj_t* screen = nullptr;
  ServiceKind kind = ServiceKind::Docker;

  lv_obj_t* enable_switch = nullptr;
  lv_obj_t* url_summary = nullptr;
  lv_obj_t* user_summary = nullptr;
  lv_obj_t* secret_summary = nullptr;
  lv_obj_t* interval_summary = nullptr;
  lv_obj_t* containers_summary = nullptr;
  lv_obj_t* status_dot = nullptr;
  lv_obj_t* status_label = nullptr;
  lv_obj_t* updated_label = nullptr;
  lv_obj_t* check_button = nullptr;
  lv_obj_t* footer = nullptr;

  void* edit_modal = nullptr;
  void* interval_modal = nullptr;
  void* container_modal = nullptr;
  bool syncing_switch = false;
};

void service_screen_create(ServiceScreen& screen, ServiceKind kind,
                           lv_event_cb_t version_cb, lv_event_cb_t menu_cb);
void service_screen_update(ServiceScreen& screen, const AppState& state);

/** field: 0 URL, 1 user (Transmission), 2 secret. */
void service_edit_field(ServiceScreen& screen, int field);
bool service_modal_visible(const ServiceScreen& screen);
void service_modal_set_text(ServiceScreen& screen, const char* text);
void service_modal_save(ServiceScreen& screen);

void service_open_interval(ServiceScreen& screen);
bool service_interval_visible(const ServiceScreen& screen);
void service_interval_select(ServiceScreen& screen, int index);
void service_interval_save(ServiceScreen& screen);
void service_interval_cancel(ServiceScreen& screen);

void service_open_containers(ServiceScreen& screen);
bool service_containers_visible(const ServiceScreen& screen);
void service_container_toggle(ServiceScreen& screen, int index);
void service_containers_save(ServiceScreen& screen);
void service_containers_cancel(ServiceScreen& screen);

/** Close all edit/interval/container overlays before deleting the screen. */
void service_close_modals(ServiceScreen& screen);

#ifdef TABLO_UI_TEST
void service_set_footer_text_for_test(ServiceScreen& screen, const char* text);
#endif

}  // namespace ui
}  // namespace tablo
